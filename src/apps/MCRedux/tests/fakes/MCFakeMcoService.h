#pragma once

#include "network/MCMcoApi.h"
#include "network/MCMcoKeys.h"
#include "network/MCMcoRooms.h"
#include "update/MCHttpSource.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <charconv>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// Port-only (Redux HD): a stand-in for MechCommander Online's two services in the process (network/MCMcoApi.h, as its
// launcher speaks to them), for the game's own MCO (network/MCMcoRooms.h): an account to sign in to, the lobby's
// players and rooms, joining and hosting, READY, a room's match started and its tickets, each answer shaped as MCO's.
// Several players' games may ask it at once (each from its own thread): one lock guards it.
namespace MCFakeMcoService
{
    using Json = nlohmann::json;

    /// <summary>A form's body as its fields, in order (its encoding undone).</summary>
    inline std::vector<std::pair<std::string, std::string>> FormFields(std::string_view body)
    {
        constexpr int HexBase = 16;
        const auto decode = [](std::string_view text)
        {
            std::string decoded;

            for (size_t i = 0; i < text.size(); i++)
            {
                if (text[i] == '+')
                {
                    decoded += ' ';
                }
                else if (text[i] == '%' && i + 2 < text.size())
                {
                    decoded += static_cast<char>(std::stoi(std::string(text.substr(i + 1, 2)), nullptr, HexBase));
                    i += 2;
                }
                else
                {
                    decoded += text[i];
                }
            }

            return decoded;
        };

        std::vector<std::pair<std::string, std::string>> fields;

        while (!body.empty())
        {
            const size_t end = std::min(body.find('&'), body.size());
            const std::string_view field = body.substr(0, end);
            const size_t equals = field.find('=');
            fields.emplace_back(decode(field.substr(0, equals)), decode(field.substr(equals + 1)));
            body.remove_prefix(std::min(end + 1, body.size()));
        }

        return fields;
    }

    inline constexpr std::string_view ChatUrl = "https://mco.test/chat_api.php";
    inline constexpr std::string_view AccountUrl = "https://mco.test/account_api.php";
    inline constexpr std::string_view StockBuild = "official-0.2.1.61";
    inline constexpr std::string_view RelayHost = "relay.mco.test";
    inline constexpr int RelayPort = 8443;
    inline constexpr std::string_view Email = "pilot@example.com";
    inline constexpr std::string_view Password = "right password";
    inline constexpr std::string_view AccountName = "PILOT";
    inline constexpr int HttpOk = 200;
    inline constexpr int HttpUnauthorized = 401;
    inline constexpr int HttpConflict = 409;
    inline constexpr int HttpForbidden = 403;
    inline constexpr int HttpTooMany = 429;
    inline constexpr int HttpUnavailable = 503;
    /// <summary>A relay's ticket's least length (the launcher's), each role's its own letter.</summary>
    inline constexpr size_t TicketLength = 64;
    /// <summary>The form field of the request MCService::HoldSessions holds, and how often it looks to let it go.</summary>
    inline constexpr std::string_view HeldAction = "action=create_session";
    /// <summary>A request's action field as its form names it, before the action.</summary>
    inline constexpr std::string_view ActionField = "action=";
    inline constexpr std::chrono::milliseconds HoldStep{2};
    /// <summary>The room's chat lines a poll brings at most (as room_poll's limit asks).</summary>
    inline constexpr size_t MessagesPerPoll = 50;
    /// <summary>The name MCO's own chat lines carry.</summary>
    inline constexpr std::string_view SystemName = "System";

    /// <summary>The stand-in (see the file's comment).</summary>
    class MCService final : public MCHttpSource::MCGet
    {
    public:
        /// <summary>A player as the lobby knows them.</summary>
        struct MCPeer
        {
            std::string ClientId;
            std::string PeerToken;
            std::string Username;
            std::string RoomId;
            bool Host = false;
            bool Ready = false;
            /// <summary>Port-only (Redux HD): the player's joins and hosts so far (room_join_order).</summary>
            int64_t JoinOrder = 0;
        };

        /// <summary>
        /// Port-only (Redux HD), as MCO 4.0.6.9: a player's request for its room's host (request_room_host), as its
        /// polls and the host's tell it; its times Unix seconds.
        /// </summary>
        struct MCHostAsk
        {
            std::string Id;
            /// <summary>Who asked (its client id), and its state: pending, accepted or rejected.</summary>
            std::string Asker;
            std::string Status = std::string(MCMcoApi::HostRequestPending);
            int64_t ExpiresAt = 0;
            int64_t CooldownUntil = 0;
            /// <summary>The host who rejected it, by name.</summary>
            std::string RejectedBy;
        };

        /// <summary>A room hosted.</summary>
        struct MCRoom
        {
            std::string RoomId;
            std::string Name;
            std::string HostClient;
            /// <summary>Port-only (Redux HD): its host's continent, as MCO says it ("EU"); none said.</summary>
            std::string HostRegion;
            int32_t MaxPlayers = MCMcoApi::RoomMost;
            std::string Password;
            std::string Build;
            std::string Content;
            /// <summary>Port-only (Redux HD): the engine it names (MCO's client's HD rooms: MCMcoApi::ReduxHdEngine).</summary>
            std::string Engine = std::string(MCMcoApi::ReduxEngine);
            /// <summary>What update_room last said of it (the mission, for our hosts).</summary>
            std::string Description;
            std::optional<Json> Match;
            /// <summary>The host said its game is hosting the match (publish_ready): the guests are told of it.</summary>
            bool Published = false;
            /// <summary>The room's chat, oldest first, each line as room_poll gives it.</summary>
            std::vector<Json> Messages;
            /// <summary>Port-only (Redux HD): lines taken back (Unsay), each poll's deleted_message_ids.</summary>
            std::vector<int64_t> Unsaid;
            /// <summary>Port-only (Redux HD), as MCO 4.0.6.9: the room's host request, one at a time.</summary>
            std::optional<MCHostAsk> HostAsk;
        };

        /// <summary>Why a player is out of their room (room_poll's exit_reason).</summary>
        struct MCExit
        {
            std::string Kind;
            std::string By;
        };

        /// <summary>A transfer for one game's MCO, asking this stand-in (the setup's Get makes one each).</summary>
        class MCTransfer final : public MCHttpSource::MCGet
        {
        public:
            explicit MCTransfer(MCService& service) : _Service(service) {}

            std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t from,
                                                              MCHttpSource::MCReply& reply) override
            {
                return _Service.Get(url, from, reply);
            }

            std::expected<void, MCHttpSource::MCGetError> Post(const std::string& url, const MCHttpSource::MCPost& post,
                                                               MCHttpSource::MCReply& reply) override
            {
                return _Service.Post(url, post, reply);
            }

        private:
            MCService& _Service;
        };

        // What the tests set.

        /// <summary>Port-only (Redux HD): an HD room's polls ask its players for their ping (room_ping).</summary>
        std::atomic<bool> AsksRoomPing = false;
        /// <summary>Port-only (Redux HD): a room hosted is named by its first poll only, not by the registration's answer.</summary>
        std::atomic<bool> NamesRoomLate = false;
        /// <summary>Port-only (Redux HD): a room hosted is refused with this HTTP status (0: taken).</summary>
        std::atomic<int> HostingRefused = 0;

        /// <summary>Port-only (Redux HD): <paramref name="name"/> is another player's: refused, as MCO does (HTTP 409).</summary>
        void TakeName(std::string name)
        {
            const std::scoped_lock lock(_Lock);
            _NamesTaken.insert(std::move(name));
        }

        /// <summary>Port-only (Redux HD): the room pings told, each "its number, ms or 'failed', relay".</summary>
        std::vector<std::string> RoomPings() const
        {
            const std::scoped_lock lock(_Lock);
            return _RoomPings;
        }

        /// <summary>The account is signed in on another computer: activate refuses without take_over.</summary>
        std::atomic<bool> ActiveElsewhere = false;
        /// <summary>An account may be made from here (creation_status).</summary>
        std::atomic<bool> CanCreate = true;
        /// <summary>MCO can't be reached.</summary>
        std::atomic<bool> Unreachable = false;
        /// <summary>
        /// MCO is too busy for the lobby's and the rooms' polls: each answered 429, asking to wait this many seconds
        /// (retry_after); 0, answered.
        /// </summary>
        std::atomic<int> BusyForSeconds = 0;
        /// <summary>The lobby's and the rooms' polls answered at once with a server error, no retry_after (HTTP 503).</summary>
        std::atomic<bool> PollsFailing = false;
        /// <summary>The stock build's ask (redux_stock_status) answered with a server error (HTTP 503).</summary>
        std::atomic<bool> StockFailing = false;
        /// <summary>Port-only (Redux HD): the matches made ask for each player's ping (redux_latency_reporting).</summary>
        std::atomic<bool> LatencyReporting = false;

        /// <summary>Port-only (Redux HD): the stock build redux_stock_status names from now on (StockBuild first).</summary>
        void SayStockBuild(std::string build)
        {
            const std::scoped_lock lock(_Lock);
            _StockSaid = std::move(build);
        }

        /// <summary>A kept sign-in's resume (the account service's session) answered as too busy (HTTP 429).</summary>
        std::atomic<bool> SessionBusy = false;
        /// <summary>A room another launcher hosts, in the lobby beside ours (its build and content as given).</summary>
        void AddRoom(MCRoom room)
        {
            const std::scoped_lock lock(_Lock);
            _Rooms[room.RoomId] = std::move(room);
        }

        /// <summary>A player in <paramref name="roomId"/> who isn't one of the games tested (READY or not).</summary>
        void AddPlayer(std::string_view roomId, std::string username, bool ready, bool host = false)
        {
            const std::scoped_lock lock(_Lock);
            const std::string id = NextHex();
            _Peers[id] = {.ClientId = id,
                          .PeerToken = NextHex(MCMcoApi::TokenDigits),
                          .Username = std::move(username),
                          .RoomId = std::string(roomId),
                          .Host = host,
                          .Ready = ready};

            if (const auto room = _Rooms.find(std::string(roomId)); host && room != _Rooms.end())
            {
                room->second.HostClient = id;
            }
        }

        /// <summary>
        /// The room's host (another launcher's, as <see cref="AddPlayer"/> made it) STARTs its match, its game hosting
        /// it: the guests hear of it from their polls' start_signal.
        /// </summary>
        void StartMatch(std::string_view roomId, std::optional<std::string_view> sessionHex = std::nullopt)
        {
            const std::scoped_lock lock(_Lock);

            if (const auto room = _Rooms.find(std::string(roomId)); room != _Rooms.end())
            {
                MakeMatch(room->first, room->second);
                room->second.Published = true;

                // Port-only (Redux HD): a session named ahead, as a test's battle on our games service is keyed by it.
                if (sessionHex.has_value())
                {
                    (*room->second.Match)["session_hex"] = std::string(*sessionHex);
                }
            }
        }

        /// <summary>The room's host leaves: its room closes for everyone in it.</summary>
        void HostLeaves(std::string_view roomId)
        {
            const std::scoped_lock lock(_Lock);
            CloseRoom(std::string(roomId), "host_connection_lost");
        }

        /// <summary>
        /// Port-only (Redux HD), as MCO 4.0.6.9: <paramref name="username"/> (a player <see cref="AddPlayer"/> made) asks
        /// the host of <paramref name="roomId"/> for the room, as its launcher's Request Host does: the request's id.
        /// </summary>
        std::string AskForHost(std::string_view roomId, std::string_view username)
        {
            const std::scoped_lock lock(_Lock);
            MCRoom& room = _Rooms.at(std::string(roomId));
            room.HostAsk = MCHostAsk{
                .Id = NextHex(), .Asker = ClientIn(roomId, username), .ExpiresAt = UnixNow() + HostWaitSeconds};
            return room.HostAsk->Id;
        }

        /// <summary>Port-only (Redux HD): <paramref name="roomId"/>'s host request goes (its asker left, MCO's time ran out).</summary>
        void DropHostAsk(std::string_view roomId)
        {
            const std::scoped_lock lock(_Lock);
            _Rooms.at(std::string(roomId)).HostAsk.reset();
        }

        /// <summary>Port-only (Redux HD): <paramref name="roomId"/>'s host request as it stands.</summary>
        std::optional<MCHostAsk> HostAskOf(std::string_view roomId) const
        {
            const std::scoped_lock lock(_Lock);
            const auto room = _Rooms.find(std::string(roomId));
            return room != _Rooms.end() ? room->second.HostAsk : std::nullopt;
        }

        /// <summary>
        /// Port-only (Redux HD): the host of <paramref name="roomId"/> (a player <see cref="AddPlayer"/> made, in MCO's
        /// launcher) answers its pending host request, as respond_room_host would.
        /// </summary>
        void AnswerHostAsk(std::string_view roomId, bool accept)
        {
            const std::scoped_lock lock(_Lock);
            MCRoom& room = _Rooms.at(std::string(roomId));

            if (room.HostAsk.has_value() && room.HostAsk->Status == MCMcoApi::HostRequestPending)
            {
                Answer(room, accept);
            }
        }

        /// <summary>
        /// Port-only (Redux HD): MCO's moderators make <paramref name="username"/> the host of <paramref name="roomId"/>
        /// (its moderator_pass_host), as its chat says.
        /// </summary>
        void MoveHost(std::string_view roomId, std::string_view username)
        {
            const std::scoped_lock lock(_Lock);
            MCRoom& room = _Rooms.at(std::string(roomId));
            PassHost(room, ClientIn(roomId, username));
        }

        /// <summary>
        /// Port-only (Redux HD), as MCO 4.0.6.9: the wait after a host request is rejected (a minute; a test shortens it).
        /// </summary>
        std::atomic<int64_t> HostCooldownSeconds = 60;

        /// <summary>Port-only (Redux HD): the client id of <paramref name="username"/> in <paramref name="roomId"/>.</summary>
        std::string ClientIdOf(std::string_view roomId, std::string_view username) const
        {
            const std::scoped_lock lock(_Lock);
            return ClientIn(roomId, username);
        }

        /// <summary>Port-only (Redux HD): <paramref name="roomId"/>'s host's name, as its players see it.</summary>
        std::string HostNameOf(std::string_view roomId) const
        {
            const std::scoped_lock lock(_Lock);
            const auto room = _Rooms.find(std::string(roomId));
            const auto host = room != _Rooms.end() ? _Peers.find(room->second.HostClient) : _Peers.end();
            return host != _Peers.end() ? host->second.Username : std::string();
        }

        /// <summary>MCO refuses the chat's lines (send_message), saying so.</summary>
        std::atomic<bool> ChatRefused = false;
        /// <summary>
        /// The next update_rooms MCO answers as too busy for (HTTP 503; with <see cref="UpdateRoomRetryAfter"/>, 429 asking
        /// to wait that many seconds), each counted off as it's asked.
        /// </summary>
        std::atomic<int> UpdateRoomBusy = 0;
        std::atomic<int> UpdateRoomRetryAfter = 0;
        /// <summary>
        /// A host's create_session waits while this is set (its START under way, as MCO takes its time), then is
        /// refused while <see cref="SessionRefused"/> is.
        /// </summary>
        std::atomic<bool> HoldSessions = false;
        std::atomic<bool> SessionRefused = false;

        /// <summary>
        /// Port-only (Redux HD): each request of <paramref name="action"/> (unregister_peer...) waits, as MCO takes its
        /// time, until <see cref="LetGo"/>; one action at a time.
        /// </summary>
        void Hold(std::string_view action)
        {
            const std::scoped_lock lock(_HeldLock);
            _Held = std::format("{}{}", ActionField, action);
        }

        void LetGo()
        {
            const std::scoped_lock lock(_HeldLock);
            _Held.clear();
        }

        /// <summary>
        /// <paramref name="username"/> in <paramref name="roomId"/> says <paramref name="text"/> (a text line).
        /// Port-only (Redux HD): <paramref name="late"/>, a copy of a line taken back coming after all (as MCO's
        /// launcher guards against), kept in the chat though <see cref="Unsay"/> named it.
        /// </summary>
        void Say(std::string_view roomId, std::string_view username, std::string text, bool late = false)
        {
            const std::scoped_lock lock(_Lock);
            AppendLine(std::string(roomId),
                       {{"sender_client_id", ClientOf(username)},
                        {"username", username},
                        {"message", std::move(text)},
                        {"type", "text"}},
                       late);
        }

        /// <summary>
        /// Port-only (Redux HD): line <paramref name="id"/> in <paramref name="roomId"/> taken back: each room_poll
        /// says so (with its authors' list, as MCO does); the line itself stays, as a copy coming late.
        /// </summary>
        void Unsay(std::string_view roomId, int64_t id)
        {
            const std::scoped_lock lock(_Lock);
            MCRoom& room = _Rooms.at(std::string(roomId));
            room.Unsaid.push_back(id);
            std::erase_if(room.Messages, [&](const Json& message) { return message["id"].get<int64_t>() == id; });
        }

        /// <summary>Port-only (Redux HD): the room's polls no longer say which lines were taken back.</summary>
        void ForgetUnsaid(std::string_view roomId)
        {
            const std::scoped_lock lock(_Lock);
            _Rooms.at(std::string(roomId)).Unsaid.clear();
        }

        /// <summary>The id the next line said gets.</summary>
        int64_t NextMessageId() const
        {
            const std::scoped_lock lock(_Lock);
            return _MessageId + 1;
        }

        /// <summary>
        /// Port-only (Redux HD): <paramref name="username"/>'s next room_poll says it was removed while its own
        /// registration still names the room (a stale removal).
        /// </summary>
        void RemoveStale(std::string_view username, int32_t answers = 1)
        {
            const std::scoped_lock lock(_Lock);
            _StaleRemovals[ClientOf(username)] = answers;
        }

        size_t StaleRemovalsLeft() const
        {
            const std::scoped_lock lock(_Lock);
            return _StaleRemovals.size();
        }

        /// <summary>A line of <paramref name="fields"/> in <paramref name="roomId"/>'s chat (a picture's, MCO's own).</summary>
        void AddLine(std::string_view roomId, Json fields)
        {
            const std::scoped_lock lock(_Lock);
            AppendLine(std::string(roomId), std::move(fields));
        }

        /// <summary>
        /// <paramref name="by"/> takes <paramref name="username"/> out of <paramref name="roomId"/> (kick_peer): its
        /// next poll says so, and the room's chat.
        /// </summary>
        void Kick(std::string_view roomId, std::string_view username, std::string by)
        {
            const std::scoped_lock lock(_Lock);

            if (const std::optional<std::string> id = Unseat(roomId, username))
            {
                _Removed[*id] = {.Kind = "kicked", .By = std::move(by)};
                AppendLine(std::string(roomId), Event("removed", username));
            }
        }

        /// <summary>
        /// Port-only (Redux HD): <paramref name="username"/> (a player <see cref="AddPlayer"/> made) leaves
        /// <paramref name="roomId"/> of its own accord: its seat goes, and the room's chat says so.
        /// </summary>
        void Leave(std::string_view roomId, std::string_view username)
        {
            const std::scoped_lock lock(_Lock);

            if (Unseat(roomId, username).has_value())
            {
                AppendLine(std::string(roomId), Event("left", username));
            }
        }

        /// <summary>
        /// MCO forgets <paramref name="username"/>'s player (its guest's profile revoked): its token refused from now
        /// on, at register_peer too (peer_auth_failed), as a lapsed player's is.
        /// </summary>
        void ForgetPlayer(std::string_view username)
        {
            const std::scoped_lock lock(_Lock);

            for (auto peer = _Peers.begin(); peer != _Peers.end(); ++peer)
            {
                if (peer->second.Username == username)
                {
                    _Forgotten.push_back(peer->first);
                    _Peers.erase(peer);
                    return;
                }
            }
        }

        /// <summary>The room's chat as it stands (each line's text, or MCO's own line's event and player).</summary>
        std::vector<Json> MessagesIn(std::string_view roomId) const
        {
            const std::scoped_lock lock(_Lock);
            const auto room = _Rooms.find(std::string(roomId));
            return room == _Rooms.end() ? std::vector<Json>{} : room->second.Messages;
        }

        /// <summary>The actions asked, in order.</summary>
        std::vector<std::string> Actions() const
        {
            const std::scoped_lock lock(_Lock);
            return _Actions;
        }

        /// <summary>How many times <paramref name="action"/> was asked.</summary>
        size_t Asked(std::string_view action) const
        {
            const std::scoped_lock lock(_Lock);
            return static_cast<size_t>(std::ranges::count(_Actions, action));
        }

        /// <summary>The fields of the last <paramref name="action"/> asked (a form's, or the JSON's as text).</summary>
        std::map<std::string, std::string> LastFields(std::string_view action) const
        {
            const std::scoped_lock lock(_Lock);
            const auto last = _Last.find(std::string(action));
            return last == _Last.end() ? std::map<std::string, std::string>{} : last->second;
        }

        /// <summary>The fields of the last <paramref name="action"/> the player named <paramref name="username"/> asked.</summary>
        std::map<std::string, std::string> LastFieldsFrom(std::string_view action, std::string_view username) const
        {
            const std::scoped_lock lock(_Lock);

            for (const auto& [id, peer] : _Peers)
            {
                const auto asked = _LastFrom.find({std::string(action), id});

                if (peer.Username == username && asked != _LastFrom.end())
                {
                    return asked->second;
                }
            }

            return {};
        }

        /// <summary>Port-only (Redux HD): the pings (room_poll's latency_ms) the player <paramref name="username"/> told.</summary>
        std::vector<std::string> Pings(std::string_view username) const
        {
            const std::scoped_lock lock(_Lock);
            std::vector<std::string> told;

            for (const auto& [client, ms] : _Pings)
            {
                const auto peer = _Peers.find(client);

                if (peer != _Peers.end() && peer->second.Username == username)
                {
                    told.push_back(ms);
                }
            }

            return told;
        }

        /// <summary>The sessions closed, each with the engine it was closed with ("" for one called off).</summary>
        std::vector<std::pair<std::string, std::string>> Closed() const
        {
            const std::scoped_lock lock(_Lock);
            return _Closed;
        }

        /// <summary>The rooms hosted or added, by their ids.</summary>
        /// <summary>The room <paramref name="roomId"/> as it stands, if it's there.</summary>
        std::optional<MCRoom> RoomOf(std::string_view roomId) const
        {
            const std::scoped_lock lock(_Lock);
            const auto room = _Rooms.find(std::string(roomId));
            return room != _Rooms.end() ? std::optional<MCRoom>(room->second) : std::nullopt;
        }

        /// <summary>Whether <paramref name="username"/> sits in <paramref name="roomId"/>, and READY.</summary>
        std::optional<bool> SeatOf(std::string_view roomId, std::string_view username) const
        {
            const std::scoped_lock lock(_Lock);

            for (const auto& [id, peer] : _Peers)
            {
                if (peer.RoomId == roomId && peer.Username == username)
                {
                    return peer.Ready;
                }
            }

            return std::nullopt;
        }

        std::vector<std::string> RoomIds() const
        {
            const std::scoped_lock lock(_Lock);
            std::vector<std::string> ids;

            for (const auto& [id, room] : _Rooms)
            {
                ids.push_back(id);
            }

            return ids;
        }

        // MCHttpSource::MCGet.

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& /*url*/, uint64_t /*from*/,
                                                          MCHttpSource::MCReply& /*reply*/) override
        {
            return std::unexpected(MCHttpSource::MCGetError{.Reason = "MCO's services are only posted to"});
        }

        std::expected<void, MCHttpSource::MCGetError> Post(const std::string& url, const MCHttpSource::MCPost& post,
                                                           MCHttpSource::MCReply& reply) override
        {
            // Held outside the lock, so the test can change MCO meanwhile.
            while ((HoldSessions && post.Body.contains(HeldAction)) || Holding(post.Body))
            {
                std::this_thread::sleep_for(HoldStep);
            }

            const std::scoped_lock lock(_Lock);

            if (Unreachable)
            {
                return std::unexpected(MCHttpSource::MCGetError{.Unreachable = true, .Reason = "no connection"});
            }

            std::map<std::string, std::string> fields;

            if (url == AccountUrl)
            {
                const Json body = Json::parse(post.Body, nullptr, false);

                for (const auto& [key, value] : body.items())
                {
                    fields[key] = value.is_string() ? value.get<std::string>() : value.dump();
                }
            }
            else
            {
                for (auto& [key, value] : FormFields(post.Body))
                {
                    fields[key] = std::move(value);
                }
            }

            const std::string action = fields["action"];
            _Actions.push_back(action);
            _Last[action] = fields;
            _LastFrom[{action, fields["client_id"]}] = fields;

            if (fields.contains("latency_ms"))
            {
                _Pings.emplace_back(fields["client_id"], fields["latency_ms"]);
            }

            const auto [status, answer] = url == AccountUrl ? Account(action, fields) : Chat(action, fields);

            if (reply.Status(status, {}))
            {
                reply.Body(answer.dump());
            }

            return {};
        }

    private:
        using MCFields = std::map<std::string, std::string>;
        using MCAnswer = std::pair<int, Json>;

        static Json Success(Json fields = Json::object())
        {
            fields["success"] = true;
            return fields;
        }

        static MCAnswer Error(int status, std::string_view code, std::string_view text)
        {
            return {status, Json{{"success", false}, {"code", code}, {"error", text}}};
        }

        /// <summary>Too many requests: wait <paramref name="seconds"/> (retry_after).</summary>
        static MCAnswer TooMany(int seconds)
        {
            return {HttpTooMany, Json{{"success", false},
                                      {"code", "rate_limited"},
                                      {"error", "Too many requests."},
                                      {"retry_after", seconds}}};
        }

        std::string NextHex(size_t digits = MCMcoApi::ClientIdDigits)
        {
            constexpr std::string_view Digits = "0123456789abcdef";
            std::string hex(digits, '0');
            uint64_t n = ++_Made;

            for (size_t i = digits; i-- > 0 && n != 0; n /= Digits.size())
            {
                hex[i] = Digits[n % Digits.size()];
            }

            return hex;
        }

        Json AccountJson() const { return Json{{"client_id", _AccountClient}, {"email", Email}}; }

        Json SignInJson()
        {
            _AccountToken = NextHex(MCMcoApi::TokenDigits);
            return Success({{"account_token", _AccountToken},
                            {"expires_at", 1'900'000'000},
                            {"account", AccountJson()},
                            {"profile", {{"username", AccountName}, {"player_id", 42}}}});
        }

        MCAnswer Account(const std::string& action, MCFields& fields)
        {
            if (action == "login")
            {
                if (fields["email"] != Email || fields["password"] != Password)
                {
                    return Error(HttpUnauthorized, "invalid_credentials", "Invalid email or password.");
                }

                return {HttpOk, SignInJson()};
            }

            if (action == "session" && SessionBusy)
            {
                return TooMany(0);
            }

            if (action == "session")
            {
                if (fields["account_token"] != _AccountToken || _AccountToken.empty())
                {
                    return Error(HttpUnauthorized, "account_session_invalid", "The session has ended.");
                }

                return {HttpOk, Success({{"account", AccountJson()}, {"profile", {{"username", AccountName}}}})};
            }

            if (action == "activate")
            {
                if (ActiveElsewhere && fields["take_over"] != "true")
                {
                    return Error(HttpConflict, MCMcoApi::ActiveDeviceCode, "Signed in on another device.");
                }

                ActiveElsewhere = false;
                const std::string token = NextHex(MCMcoApi::TokenDigits);
                _Peers[_AccountClient] = {
                    .ClientId = _AccountClient, .PeerToken = token, .Username = std::string(AccountName)};
                return {HttpOk, Success({{"peer_token", token}})};
            }

            if (action == "logout")
            {
                _AccountToken.clear();
                return {HttpOk, Success()};
            }

            if (action == "creation_status")
            {
                return {HttpOk, Success({{"available", CanCreate.load()}})};
            }

            if (action == "create" || action == "secure")
            {
                _AccountClient = fields["client_id"].empty() ? NextHex() : fields["client_id"];
                return {HttpOk, SignInJson()};
            }

            return Error(HttpForbidden, "unknown_action", "Unknown action.");
        }

        /// <summary>The room's match as create_session makes it, for the players in it now.</summary>
        void MakeMatch(const std::string& roomId, MCRoom& room)
        {
            int32_t players = 0;

            for (const auto& [id, each] : _Peers)
            {
                players += each.RoomId == roomId ? 1 : 0;
            }

            room.Match = Json{{"engine_protocol", MCMcoApi::EngineProtocol},
                              {"session_hex", NextHex()},
                              {"room_id", roomId},
                              {"engine_build", room.Build},
                              {"engine_content", room.Content},
                              {"stock_host", RelayHost},
                              {"stock_port", RelayPort},
                              {"capacity", players},
                              {"redux_latency_reporting", LatencyReporting.load()}};
        }

        Json RoomJson(const MCRoom& room) const
        {
            int32_t players = 0;
            std::string host;

            for (const auto& [id, peer] : _Peers)
            {
                players += peer.RoomId == room.RoomId ? 1 : 0;
                host = id == room.HostClient ? peer.Username : host;
            }

            return {{"room_id", room.RoomId},
                    {"name", room.Name},
                    {"host", host},
                    {"host_region", room.HostRegion},
                    {"engine", room.Engine},
                    {"engine_build", room.Build},
                    {"engine_content", room.Content},
                    {"player_count", players},
                    {"max_players", room.MaxPlayers},
                    {"in_game", room.Match.has_value()},
                    {"locked", !room.Password.empty()},
                    {"admission_closed", false}};
        }

        Json PeerJson(const MCPeer& peer) const
        {
            const auto room = _Rooms.find(peer.RoomId);
            return {{"client_id", peer.ClientId},
                    {"room_id", peer.RoomId},
                    {"room", room == _Rooms.end() ? std::string(MCMcoApi::LobbyRoom) : room->second.Name}};
        }

        void CloseRoom(const std::string& roomId, std::string why)
        {
            for (auto& [id, peer] : _Peers)
            {
                if (peer.RoomId == roomId)
                {
                    peer.RoomId.clear();
                    _Removed[id] = {.Kind = why};
                }
            }

            _Rooms.erase(roomId);
        }

        /// <summary>
        /// <paramref name="username"/>'s seat in <paramref name="roomId"/> taken from it (under the lock): its MCO id, none
        /// when it has none there.
        /// </summary>
        std::optional<std::string> Unseat(std::string_view roomId, std::string_view username)
        {
            for (auto& [id, peer] : _Peers)
            {
                if (peer.RoomId == roomId && peer.Username == username)
                {
                    peer.RoomId.clear();
                    return id;
                }
            }

            return std::nullopt;
        }

        /// <summary>MCO's own line of <paramref name="event"/> about <paramref name="player"/>.</summary>
        static Json Event(std::string_view event, std::string_view player)
        {
            return {{"sender_client_id", ""},
                    {"username", SystemName},
                    {"message", ""},
                    {"room_event", event},
                    {"event_player", player}};
        }

        /// <summary>
        /// <paramref name="peer"/> out of its room: a room it hosted closes for the others; a guest's leaving is said in
        /// its chat.
        /// </summary>
        void OutOfRoom(MCPeer& peer)
        {
            if (const auto room = _Rooms.find(peer.RoomId); room != _Rooms.end() && room->second.HostAsk.has_value() &&
                                                            room->second.HostAsk->Asker == peer.ClientId)
            {
                room->second.HostAsk.reset();
            }

            if (peer.Host && !peer.RoomId.empty())
            {
                peer.Host = false;
                CloseRoom(std::exchange(peer.RoomId, {}), "closed");
            }
            else if (!peer.RoomId.empty())
            {
                AppendLine(peer.RoomId, Event("left", peer.Username));
            }

            peer.RoomId.clear();
            peer.Host = false;
        }

        /// <summary>
        /// Port-only (Redux HD): whether a request naming the seat it's for (expected_room_id, and
        /// expected_room_join_order when given) is for another than <paramref name="peer"/>'s, which MCO leaves alone. One
        /// naming none is for any.
        /// </summary>
        static bool ForAnotherSeat(const MCPeer& peer, const MCFields& fields)
        {
            const auto room = fields.find("expected_room_id");

            if (room == fields.end())
            {
                return false;
            }

            const auto order = fields.find("expected_room_join_order");
            return room->second != peer.RoomId ||
                   (order != fields.end() && order->second != std::to_string(peer.JoinOrder));
        }

        /// <summary>Whether a request of <paramref name="body"/> is held (<see cref="Hold"/>).</summary>
        bool Holding(const std::string& body) const
        {
            const std::scoped_lock lock(_HeldLock);
            return !_Held.empty() && body.contains(_Held);
        }

        /// <summary>A line in the room's chat, numbered on from MCO's last (under the lock).</summary>
        void AppendLine(const std::string& roomId, Json fields, bool late = false)
        {
            if (const auto room = _Rooms.find(roomId); room != _Rooms.end())
            {
                fields["id"] = ++_MessageId;

                // MCO keeps no line it took back (a late copy aside).
                if (late || std::ranges::find(room->second.Unsaid, _MessageId) == room->second.Unsaid.end())
                {
                    room->second.Messages.push_back(std::move(fields));
                }
            }
        }

        /// <summary>This computer's clock as MCO's server_now, in Unix seconds.</summary>
        static int64_t UnixNow()
        {
            return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        }

        /// <summary>
        /// Port-only (Redux HD): <paramref name="room"/> handed to <paramref name="clientId"/> (under the lock): its host
        /// flags moved, and its chat saying so.
        /// </summary>
        void PassHost(MCRoom& room, const std::string& clientId)
        {
            const auto target = _Peers.find(clientId);

            if (target == _Peers.end() || target->second.RoomId != room.RoomId)
            {
                return;
            }

            if (const auto old = _Peers.find(room.HostClient); old != _Peers.end())
            {
                old->second.Host = false;
            }

            room.HostClient = clientId;
            target->second.Host = true;
            AppendLine(room.RoomId, Event("host_transferred", target->second.Username));
        }

        /// <summary>
        /// Port-only (Redux HD): <paramref name="room"/>'s pending host request answered (under the lock): accepted, its
        /// asker the host; rejected, its asker waits before asking again.
        /// </summary>
        void Answer(MCRoom& room, bool accept)
        {
            MCHostAsk& ask = *room.HostAsk;

            if (accept)
            {
                ask.Status = std::string(MCMcoApi::HostRequestAccepted);
                PassHost(room, ask.Asker);
                return;
            }

            const auto host = _Peers.find(room.HostClient);
            ask.Status = std::string(MCMcoApi::HostRequestRejected);
            ask.RejectedBy = host != _Peers.end() ? host->second.Username : std::string();
            ask.CooldownUntil = UnixNow() + HostCooldownSeconds.load();
        }

        /// <summary>
        /// Port-only (Redux HD), as MCO 4.0.6.9: <paramref name="room"/>'s host request for <paramref name="peer"/>'s
        /// poll: asked of it as the host while pending, or its own; none for the others.
        /// </summary>
        std::optional<Json> HostAskJson(const MCRoom& room, const MCPeer& peer) const
        {
            if (!room.HostAsk.has_value())
            {
                return std::nullopt;
            }

            const MCHostAsk& ask = *room.HostAsk;
            const bool pending = ask.Status == MCMcoApi::HostRequestPending;

            if (room.HostClient == peer.ClientId && ask.Asker != peer.ClientId)
            {
                const auto asker = _Peers.find(ask.Asker);

                if (!pending || asker == _Peers.end())
                {
                    return std::nullopt;
                }

                return Json{{"id", ask.Id},
                            {"status", ask.Status},
                            {"incoming", true},
                            {"name", asker->second.Username},
                            {"expires_at", ask.ExpiresAt},
                            {"server_now", UnixNow()}};
            }

            if (ask.Asker != peer.ClientId)
            {
                return std::nullopt;
            }

            Json own = {{"id", ask.Id},
                        {"status", ask.Status},
                        {"incoming", false},
                        {"expires_at", pending ? ask.ExpiresAt : 0},
                        {"cooldown_until", ask.CooldownUntil},
                        {"server_now", UnixNow()}};

            if (!pending && !ask.RejectedBy.empty())
            {
                own["rejection"] = {{"id", ask.Id}, {"host_name", ask.RejectedBy}};
                own["host_name"] = ask.RejectedBy;
            }

            return own;
        }

        /// <summary>update_room, kick_peer or transfer_host from <paramref name="peer"/>, which must host <paramref name="room"/>.</summary>
        MCAnswer HostCall(const std::string& action, MCFields& fields, MCPeer& peer, MCRoom& room)
        {
            if (room.HostClient != peer.ClientId)
            {
                return Error(HttpForbidden, "not_host", "Only the host can do that.");
            }

            if (action == "update_room")
            {
                // As MCO (27 Nov's live test): no edit while the room's match is on.
                if (room.Match.has_value())
                {
                    return Error(HttpConflict, "session_active",
                                 "Finish the current game/session before editing the room.");
                }

                room.Name = fields["new_name"];
                room.Description = fields["description"];
                room.MaxPlayers = std::stoi(fields["max_players"]);

                // As 4.0.6.9's Edit Room: a password sent is the room's now ("" unlocks it); none, it stays.
                if (fields.contains("password"))
                {
                    room.Password = fields["password"];
                }

                return {HttpOk, Success()};
            }

            const auto target = _Peers.find(fields["target_client_id"]);

            if (target == _Peers.end() || target->second.RoomId != room.RoomId || target->first == peer.ClientId)
            {
                return Error(HttpForbidden, "peer_not_found", "That player isn't in the room.");
            }

            if (action == "kick_peer")
            {
                target->second.RoomId.clear();
                _Removed[target->first] = {.Kind = "kicked", .By = peer.Username};
                AppendLine(room.RoomId, Event("removed", target->second.Username));
                return {HttpOk, Success()};
            }

            room.HostClient = target->first;
            target->second.Host = true;
            peer.Host = false;
            return {HttpOk, Success()};
        }

        /// <summary>Port-only (Redux HD): the client id of <paramref name="username"/> in <paramref name="roomId"/> (the lobby may name two alike).</summary>
        std::string ClientIn(std::string_view roomId, std::string_view username) const
        {
            for (const auto& [id, peer] : _Peers)
            {
                if (peer.RoomId == roomId && peer.Username == username)
                {
                    return id;
                }
            }

            return {};
        }

        std::string ClientOf(std::string_view username) const
        {
            for (const auto& [id, peer] : _Peers)
            {
                if (peer.Username == username)
                {
                    return id;
                }
            }

            return {};
        }

        MCAnswer Chat(const std::string& action, MCFields& fields)
        {
            const std::string client = fields["client_id"];

            if (action == "register_peer")
            {
                if (std::ranges::find(_Forgotten, client) != _Forgotten.end())
                {
                    return Error(HttpUnauthorized, "peer_auth_failed", "Unknown player.");
                }

                if (const int refused = HostingRefused; refused != 0 && fields["is_host"] == "1")
                {
                    return Error(refused, "no_hosting", "You can't host a room.");
                }

                if (_NamesTaken.contains(fields["username"]))
                {
                    return Error(HttpConflict, MCMcoApi::NameTakenCode, "That player name is already in use.");
                }

                MCPeer& peer = _Peers[client];

                // Port-only (Redux HD): a leaving for another seat than the player's leaves it alone.
                if (fields["room"] == MCMcoApi::LobbyRoom && !peer.PeerToken.empty() && ForAnotherSeat(peer, fields))
                {
                    return {HttpOk, Success({{"peer_token", peer.PeerToken}, {"peer", PeerJson(peer)}})};
                }

                const bool fresh = peer.PeerToken.empty();
                peer.ClientId = client;
                peer.Username = fields["username"];
                peer.PeerToken = fresh ? NextHex(MCMcoApi::TokenDigits) : peer.PeerToken;
                _Removed.erase(client);
                OutOfRoom(peer);

                if (fields["is_host"] == "1")
                {
                    const std::string id = NextHex();
                    _Rooms[id] = {.RoomId = id,
                                  .Name = fields["room"],
                                  .HostClient = client,
                                  .MaxPlayers = std::stoi(fields["max_players"]),
                                  .Password = fields["password"],
                                  .Build = fields["engine_build"],
                                  .Content = fields["engine_content"],
                                  .Engine = fields["engine"]};
                    peer.RoomId = id;
                    peer.Host = true;
                    peer.Ready = true;
                    peer.JoinOrder++;
                }
                else if (fields["room"] != MCMcoApi::LobbyRoom)
                {
                    const auto room = _Rooms.find(fields["room_id"]);

                    if (room == _Rooms.end())
                    {
                        return Error(HttpForbidden, "room_not_found", "That room is gone.");
                    }

                    if (room->second.Password != fields["password"])
                    {
                        return Error(HttpForbidden, "wrong_password", "Wrong room password.");
                    }

                    peer.RoomId = room->first;
                    peer.Ready = fields["is_ready"] == "1";
                    peer.JoinOrder++;
                    AppendLine(room->first, Event("joined", peer.Username));
                }

                Json answer = Success(
                    {{"peer_token", peer.PeerToken}, {"peer", PeerJson(peer)}, {"room_join_order", peer.JoinOrder}});

                if (NamesRoomLate)
                {
                    answer["peer"].erase("room_id");
                }

                return {HttpOk, answer};
            }

            const auto known = _Peers.find(client);

            if (known == _Peers.end() || known->second.PeerToken != fields["peer_token"])
            {
                return Error(HttpUnauthorized, "peer_auth_failed", "Unknown player.");
            }

            MCPeer& peer = known->second;

            if (const int busy = BusyForSeconds; busy > 0 && (action == "lobby_poll" || action == "room_poll"))
            {
                return TooMany(busy);
            }

            if (PollsFailing && (action == "lobby_poll" || action == "room_poll"))
            {
                return Error(HttpUnavailable, "server_busy", "The server is busy. Try again.");
            }

            if (action == "unregister_peer" && ForAnotherSeat(peer, fields))
            {
                return {HttpOk, Success()};
            }

            if (action == "unregister_peer")
            {
                // Port-only (Redux HD): out of MCO's lobby with its seat, as register_peer leaves one.
                OutOfRoom(peer);
                _Peers.erase(known);
                return {HttpOk, Success()};
            }

            if (action == "redux_stock_status" && StockFailing)
            {
                return Error(HttpUnavailable, "server_busy", "The server is busy. Try again.");
            }

            if (action == "redux_stock_status")
            {
                return {HttpOk, Success({{"stock_pilot_build", _StockSaid}})};
            }

            if (action == "lobby_poll" || action == "get_rooms")
            {
                Json rooms = Json::array();
                Json peers = Json::array();

                for (const auto& [id, room] : _Rooms)
                {
                    rooms.push_back(RoomJson(room));
                }

                for (const auto& [id, each] : _Peers)
                {
                    peers.push_back({{"client_id", id}, {"username", each.Username}});
                }

                return {HttpOk, Success({{"rooms", rooms}, {"peers", peers}})};
            }

            if (action == "room_poll")
            {
                if (const auto removed = _Removed.find(client); removed != _Removed.end())
                {
                    Json reason = {{"kind", removed->second.Kind}};

                    if (!removed->second.By.empty())
                    {
                        reason["by"] = removed->second.By;
                    }

                    return {HttpOk, Success({{"removed", true}, {"exit_reason", reason}})};
                }

                const auto room = _Rooms.find(peer.RoomId);

                if (room == _Rooms.end())
                {
                    return {HttpOk, Success({{"peer", PeerJson(peer)}})};
                }

                Json players = Json::array();

                for (const auto& [id, each] : _Peers)
                {
                    if (each.RoomId == peer.RoomId)
                    {
                        players.push_back({{"client_id", id},
                                           {"username", each.Username},
                                           {"is_ready", each.Ready ? 1 : 0},
                                           {"is_host", id == room->second.HostClient ? 1 : 0}});
                    }
                }

                // A stale removal: no players, no chat, a cursor far on, its registration still in the room.
                if (const auto stale = _StaleRemovals.find(client); stale != _StaleRemovals.end())
                {
                    if (--stale->second <= 0)
                    {
                        _StaleRemovals.erase(stale);
                    }

                    return {HttpOk, Success({{"removed", true},
                                             {"peers", Json::array()},
                                             {"last_id", _MessageId + StaleCursorAhead},
                                             {"peer", PeerJson(peer)}})};
                }

                Json answer = Success({{"peers", players},
                                       {"room_settings",
                                        {{"name", room->second.Name},
                                         {"engine_build", room->second.Build},
                                         {"engine_content", room->second.Content}}},
                                       {"peer", PeerJson(peer)}});

                if (room->second.Match && room->second.Published && !peer.Host)
                {
                    answer["start_signal"] = *room->second.Match;
                }

                // The chat after the poll's last_id: its newest lines when there are more than a poll brings.
                int64_t after = 0;
                std::from_chars(fields["last_id"].data(), fields["last_id"].data() + fields["last_id"].size(), after);
                Json messages = Json::array();

                for (const Json& message : room->second.Messages)
                {
                    if (message["id"].get<int64_t>() > after)
                    {
                        messages.push_back(message);
                    }
                }

                if (messages.size() > MessagesPerPoll)
                {
                    messages.erase(messages.begin(), messages.end() - static_cast<std::ptrdiff_t>(MessagesPerPoll));
                }

                answer["messages"] = messages;
                answer["last_id"] = _MessageId;

                if (AsksRoomPing && fields.contains("room_ping_protocol"))
                {
                    if (fields["room_ping_sequence"] == std::to_string(_RoomPings.size() + 1))
                    {
                        _RoomPings.push_back(
                            std::format("{} {} {}", fields["room_ping_sequence"],
                                        fields.contains("room_ping_ms") ? "ms" : fields["room_ping_result"],
                                        fields["room_ping_relay"]));
                    }

                    answer["room_ping"] = {{"room_id", room->first},
                                           {"seat", peer.JoinOrder},
                                           {"next_sequence", _RoomPings.size() + 1},
                                           {"host", RelayHost},
                                           {"port", RelayPort}};
                }

                if (std::optional<Json> ask = HostAskJson(room->second, peer))
                {
                    answer["host_request"] = std::move(*ask);
                }

                if (!room->second.Unsaid.empty())
                {
                    answer["identity_sequence"] = 1;
                    answer["author_identities"] = Json::array();
                    answer["deleted_message_ids"] = room->second.Unsaid;
                }

                return {HttpOk, answer};
            }

            if (action == "heartbeat")
            {
                peer.Ready = fields["is_ready"] == "1";
                return {HttpOk, Success()};
            }

            const auto room = _Rooms.find(peer.RoomId);

            if (room == _Rooms.end())
            {
                return Error(HttpForbidden, "not_in_room", "Not in a room.");
            }

            // The host's own calls (Port-only, Redux HD: SPEC-mco-hosting.md), as the launcher's room window makes them.
            if (action == "update_room" && UpdateRoomBusy > 0)
            {
                UpdateRoomBusy--;

                if (const int wait = UpdateRoomRetryAfter; wait > 0)
                {
                    return TooMany(wait);
                }

                return Error(HttpUnavailable, "server_busy", "The server is busy. Try again.");
            }

            // Port-only (Redux HD), as MCO 4.0.6.9's host requests.
            if (action == "respond_room_host")
            {
                MCRoom& asked = room->second;

                if (asked.HostClient != client)
                {
                    return Error(HttpForbidden, "not_host", "Only the host can do that.");
                }

                if (fields["room_id"] != asked.RoomId || !asked.HostAsk.has_value() ||
                    asked.HostAsk->Id != fields["request_id"] || asked.HostAsk->Status != MCMcoApi::HostRequestPending)
                {
                    return Error(HttpConflict, "host_request_missing", "That request is no longer pending.");
                }

                Answer(asked, fields["decision"] == MCMcoApi::HostRequestAccepted);
                return {HttpOk, Success()};
            }

            if (action == "request_room_host")
            {
                MCRoom& asked = room->second;
                const int64_t now = UnixNow();

                if (fields["room_id"] != asked.RoomId || fields["expected_host_id"] != asked.HostClient ||
                    asked.HostClient == client)
                {
                    return Error(HttpConflict, "host_changed", "The room's host has changed.");
                }

                if (asked.HostAsk.has_value() && asked.HostAsk->Asker == client && asked.HostAsk->CooldownUntil > now)
                {
                    return Error(HttpTooMany, "host_request_cooldown", "Please wait before asking again.");
                }

                if (asked.HostAsk.has_value() && asked.HostAsk->Status == MCMcoApi::HostRequestPending)
                {
                    return Error(HttpConflict, "host_request_pending", "A request is already pending.");
                }

                asked.HostAsk = MCHostAsk{.Id = NextHex(), .Asker = client, .ExpiresAt = now + HostWaitSeconds};
                return {HttpOk, Success({{"expires_at", asked.HostAsk->ExpiresAt}, {"server_now", now}})};
            }

            if (action == "update_room" || action == "kick_peer" || action == "transfer_host")
            {
                return HostCall(action, fields, peer, room->second);
            }

            if (action == "send_message" && ForAnotherSeat(peer, fields))
            {
                return {HttpOk, Success()};
            }

            if (action == "send_message")
            {
                if (ChatRefused)
                {
                    return Error(HttpForbidden, "chat_blocked", "You can't chat in this room.");
                }

                AppendLine(room->first, {{"sender_client_id", client},
                                         {"username", peer.Username},
                                         {"message", fields["message"]},
                                         {"request_id", fields["request_id"]},
                                         {"type", "text"}});
                return {HttpOk, Success({{"message_id", _MessageId}})};
            }

            if (action == "create_session" && SessionRefused)
            {
                return Error(HttpUnavailable, "session_failed", "The match couldn't be made. Try again.");
            }

            if (action == "create_session")
            {
                MakeMatch(room->first, room->second);
                return {HttpOk, Success(*room->second.Match)};
            }

            if (action == "publish_ready")
            {
                room->second.Published = room->second.Match.has_value();
                return {HttpOk, Success()};
            }

            if (action == "report_session_missing")
            {
                return {HttpOk, Success()};
            }

            if (action == "close_session")
            {
                _Closed.emplace_back(fields["session_hex"], fields["engine_build"]);
                room->second.Match.reset();
                room->second.Published = false;
                return {HttpOk, Success()};
            }

            if (action == "redux_ticket")
            {
                if (!room->second.Match)
                {
                    return Error(HttpForbidden, "session_missing", "The session is no longer available.");
                }

                const bool host = room->second.HostClient == client;
                return {HttpOk, Success({{"admission",
                                          {{"protocol", MCMcoApi::EngineProtocol},
                                           {"host", RelayHost},
                                           {"port", RelayPort},
                                           {"peer", client},
                                           {"room", (*room->second.Match)["session_hex"]},
                                           {"room_id", room->first},
                                           {"role", host ? "host" : "join"},
                                           {"ticket", std::string(TicketLength, host ? 'H' : 'J')}}}})};
            }

            return Error(HttpForbidden, "unknown_action", "Unknown action.");
        }

        mutable std::mutex _Lock;
        uint64_t _Made = 0;
        /// <summary>
        /// The action field held (<see cref="Hold"/>), empty for none; under its own lock, as a held request waits
        /// outside _Lock.
        /// </summary>
        mutable std::mutex _HeldLock;
        std::string _Held;
        std::set<std::string> _NamesTaken;
        std::vector<std::string> _RoomPings;
        std::string _AccountClient = std::string(MCMcoApi::ClientIdDigits, 'c');
        std::string _AccountToken;
        std::map<std::string, MCPeer> _Peers;
        std::map<std::string, MCRoom> _Rooms;
        std::map<std::string, MCExit> _Removed;
        /// <summary>The stale removals each player's polls are yet to be answered with.</summary>
        std::map<std::string, int32_t> _StaleRemovals;
        /// <summary>How far on a stale removal's cursor points, past every line said (it must not be followed).</summary>
        static constexpr int64_t StaleCursorAhead = 1000;
        /// <summary>Port-only (Redux HD), as MCO 4.0.6.9: a host request's 5 minutes.</summary>
        static constexpr int64_t HostWaitSeconds = 300;
        /// <summary>The players MCO forgot (ForgetPlayer), by their client ids.</summary>
        std::vector<std::string> _Forgotten;
        int64_t _MessageId = 0;
        std::vector<std::string> _Actions;
        std::map<std::string, MCFields> _Last;
        std::map<std::pair<std::string, std::string>, MCFields> _LastFrom;
        std::vector<std::pair<std::string, std::string>> _Closed;
        /// <summary>Port-only (Redux HD): each ping told (room_poll's latency_ms), by the client that told it.</summary>
        std::vector<std::pair<std::string, std::string>> _Pings;
        std::string _StockSaid = std::string(StockBuild);
    };

    /// <summary>The sign-in's store as the tests keep it: in memory.</summary>
    class MCMemoryKeys final : public MCMcoKeys
    {
    public:
        std::optional<MCMcoKept> Load() override
        {
            const std::scoped_lock lock(_Lock);
            return _Kept;
        }

        bool Save(const MCMcoKept& kept) override
        {
            const std::scoped_lock lock(_Lock);
            _Kept = kept;
            return true;
        }

        void Erase() override
        {
            const std::scoped_lock lock(_Lock);
            _Kept.reset();
        }

        std::optional<MCMcoKept> Now() const
        {
            const std::scoped_lock lock(_Lock);
            return _Kept;
        }

    private:
        mutable std::mutex _Lock;
        std::optional<MCMcoKept> _Kept;
    };

    /// <summary>The game data's fingerprint the tests' games have, and another's.</summary>
    inline const std::string Content(MCMcoApi::TokenDigits, '9');
    inline const std::string OtherContent(MCMcoApi::TokenDigits, '8');

    /// <summary>
    /// How long a room's polls fail before the room is given up in the tests (the game's is ten seconds): a few of their
    /// polls, which come every 20-30 ms.
    /// </summary>
    inline constexpr std::chrono::milliseconds RoomLostAfter{200};

    /// <summary>
    /// MCO in a test's game, asking <paramref name="mco"/>, its match's relay dialled by <paramref name="dial"/> (none:
    /// no match), its polls every <paramref name="pollLeast"/> to <paramref name="pollMost"/>, a room given up after
    /// <see cref="RoomLostAfter"/> of failed polls.
    /// </summary>
    inline MCMcoSetup Setup(MCService& mco, std::shared_ptr<MCMcoKeys> keys,
                            std::function<MCMcoBridge::MCDial(const MCMcoApi::MCMatch&)> dial = {},
                            std::string content = Content, std::chrono::milliseconds pollLeast = MCMcoSetup{}.PollLeast,
                            std::chrono::milliseconds pollMost = MCMcoSetup{}.PollMost)
    {
        return MCMcoSetup{.Get = [&mco] { return std::make_unique<MCService::MCTransfer>(mco); },
                          .Client = {.DeviceId = std::string(MCMcoApi::TokenDigits, 'e'),
                                     .UserAgent = "MechCommanderReduxHD/test (macOS 26.5)",
                                     .ClientOs = "{}",
                                     .Chat = std::string(ChatUrl),
                                     .Account = std::string(AccountUrl)},
                          .Keys = std::move(keys),
                          .Dial = std::move(dial),
                          .Content = [content] { return std::expected<std::string, std::string>(content); },
                          .PollLeast = pollLeast,
                          .PollMost = pollMost,
                          .RoomLostAfter = RoomLostAfter};
    }

    /// <summary>A room another launcher hosts on MCO's stock build, with <paramref name="content"/>'s data.</summary>
    inline MCService::MCRoom OthersRoom(std::string id, std::string name, std::string content = Content)
    {
        return {.RoomId = std::move(id),
                .Name = std::move(name),
                .Build = std::string(StockBuild),
                .Content = std::move(content)};
    }
}
