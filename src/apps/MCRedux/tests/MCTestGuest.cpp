#include "stdafx.h"
#include "MCTestGuest.h"
#include "linkup/MCFidpGroup.h"
#include "ai/MCTacticalOrder.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCDeploy.h"
#include "main/MCForceMessages.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "network/MCGameDataHash.h"

// The bodies of MCTestGuest.h's: some 34 files include it, and a change here compiles this one alone.

namespace MCTestGuest
{
    uint32_t Connect(MCDirectPlay& directPlay, std::string_view address)
    {
        const auto provider = std::bit_cast<std::array<uint8_t, sizeof(_GUID)>>(MCDirectPlayGuids::DPSPGUID_TCPIP);
        std::vector<uint8_t> host(address.begin(), address.end());
        host.push_back(0);
        const std::array<DPCOMPOUNDADDRESSELEMENT, 2> elements{
            DPCOMPOUNDADDRESSELEMENT{MCDirectPlayGuids::DPAID_ServiceProvider,
                                     std::vector<uint8_t>(provider.begin(), provider.end())},
            DPCOMPOUNDADDRESSELEMENT{MCDirectPlayGuids::DPAID_INet, host}};
        return directPlay.InitializeConnection(MCDirectPlay::CreateCompoundAddress(elements), 0);
    }

    void Peer::SendRoomEnds(uint32_t to, int32_t how)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(MCMPMessageType::RoomEnds);
        message.Value = how;
        Send(to, message);
    }

    std::vector<int32_t> Peer::RoomEnds()
    {
        const std::lock_guard lock(_Mutex);
        return _RoomEnds;
    }

    void Peer::StartListening(uint32_t id)
    {
        _Id = id;
        _Stop = false;
        _Listener = std::thread(
            [this]
            {
                while (!_Stop)
                {
                    if (_Held)
                    {
                        SDL_Delay(1);
                        continue;
                    }

                    std::array<uint8_t, 4096> buffer{};
                    uint32_t size = 0;
                    uint32_t from = 0;
                    uint32_t to = 0;

                    while (_DirectPlay.Receive(from, to, DPRECEIVE_ALL, buffer, size) == DP_OK)
                    {
                        const std::span<const uint8_t> message =
                            std::span<const uint8_t>(buffer).first(std::min<size_t>(size, buffer.size()));
                        NoteSession(from, message);
                        Take(from, message);
                        KeepRecorded(from, message);
                    }

                    SendWaiting();
                    EachPass();
                    _DirectPlay.Pump();
                    SDL_Delay(1);
                }
            });
    }

    void Peer::StopListening()
    {
        _Stop = true;

        if (_Listener.joinable())
        {
            _Listener.join();
        }
    }

    void Peer::Disconnect()
    {
        FinishSending();
        _DirectPlay.Close();
    }

    void Peer::FinishSending()
    {
        constexpr int32_t MostWaits = 200;
        constexpr int32_t Flushes = 20;

        for (int32_t wait = 0; wait < MostWaits && Sending(); wait++)
        {
            SDL_Delay(1);
        }

        StopListening();

        for (int32_t flush = 0; flush < Flushes; flush++)
        {
            _DirectPlay.Pump();
            SDL_Delay(1);
        }
    }

    void Peer::SendBytes(uint32_t to, std::span<const uint8_t> bytes)
    {
        const std::lock_guard lock(_Mutex);
        _ToSend.emplace_back(to, std::vector<uint8_t>(bytes.begin(), bytes.end()));
    }

    bool Peer::Counted(uint16_t type, std::span<const uint8_t> message)
    {
        if (type == static_cast<uint16_t>(MCMPMessageType::RoomEnds) && message.size() >= sizeof(MCMPLongMessage))
        {
            const std::lock_guard lock(_Mutex);
            _RoomEnds.push_back(ReadLinkupMessage<MCMPLongMessage>(message).Value);
            return true;
        }

        if (type == static_cast<uint16_t>(MCMPMessageType::Updating))
        {
            _Updatings++;
            return true;
        }

        if (type == static_cast<uint16_t>(MCMPMessageType::RestartOff))
        {
            _RestartOffs++;
            return true;
        }

        return false;
    }

    void Peer::SendRulesTo(uint32_t to, uint32_t rules)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(MCMPMessageType::PlayerRules);
        message.Value = static_cast<int32_t>(rules);
        Send(to, message);
    }

    void Peer::SendNotice(uint32_t to, MCMPMessageType type)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(type);
        Send(to, message);
    }

    void Peer::NoteSession(uint32_t from, std::span<const uint8_t> message)
    {
        uint32_t type = 0;

        if (from == DPID_SYSMSG && message.size() >= sizeof(type))
        {
            std::memcpy(&type, message.data(), sizeof(type));
            _Lost = _Lost || type == DPSYS_SESSIONLOST;
            _Hosts = _Hosts || type == DPSYS_HOST;
        }

        if (type == DPSYS_DESTROYPLAYERORGROUP && message.size() >= sizeof(DPMSG_DESTROYPLAYERORGROUP))
        {
            const std::lock_guard lock(_Mutex);
            _Left.insert(ReadLinkupMessage<DPMSG_DESTROYPLAYERORGROUP>(message).dpId);
        }
    }

    bool Peer::HeardLeave(uint32_t id)
    {
        const std::lock_guard lock(_Mutex);
        return _Left.contains(id);
    }

    void Peer::RecordAll(std::optional<uint32_t> from)
    {
        _RecordedFrom = from.value_or(0);
        _Recording = true;
    }

    std::vector<std::vector<uint8_t>> Peer::Recorded()
    {
        const std::lock_guard lock(_Mutex);
        return _Recorded;
    }

    void Peer::KeepRecorded(uint32_t from, std::span<const uint8_t> message)
    {
        if (!_Recording || message.size() < sizeof(MCFIMessageHeader) || (_RecordedFrom != 0 && from != _RecordedFrom))
        {
            return;
        }

        const uint16_t type = ReadLinkupMessage<MCFIMessageHeader>(message).Type();

        if (type == static_cast<uint16_t>(MCLinkupMessageType::Verify) ||
            type == static_cast<uint16_t>(MCLinkupMessageType::Ping) ||
            type == static_cast<uint16_t>(MCLinkupMessageType::Latency))
        {
            return;
        }

        const std::lock_guard lock(_Mutex);

        if (_RecordedTaken.emplace(message.begin(), message.end()).second)
        {
            _Recorded.emplace_back(message.begin(), message.end());
        }
    }

    void Peer::PutInGroup(uint32_t group, uint32_t player, bool in)
    {
        const std::lock_guard lock(_Mutex);
        _GroupChanges.push_back({.Group = group, .Player = player, .In = in});
    }

    bool Peer::Sending()
    {
        const std::lock_guard lock(_Mutex);
        return !_ToSend.empty() || !_GroupChanges.empty();
    }

    void Peer::SendWaiting()
    {
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> messages;
        std::vector<MCGroupChange> changes;

        {
            const std::lock_guard lock(_Mutex);
            messages.swap(_ToSend);
            changes.swap(_GroupChanges);
        }

        for (const auto& [to, bytes] : messages)
        {
            _DirectPlay.Send(_Id, to, 0, bytes);
        }

        for (const MCGroupChange& change : changes)
        {
            change.In ? _DirectPlay.AddPlayerToGroup(change.Group, change.Player)
                      : _DirectPlay.DeletePlayerFromGroup(change.Group, change.Player);
        }
    }

    bool Guest::Join(MCDirectPlay& host, std::string_view address, bool pings)
    {
        constexpr int32_t MostLooks = 40;

        if (Connect(_DirectPlay, address) != DP_OK)
        {
            return false;
        }

        DPSESSIONDESC2 found{};
        bool foundOne = false;

        for (int32_t attempt = 0; attempt < MostLooks && !foundOne; attempt++)
        {
            DPSESSIONDESC2 desc{};
            desc.dwSize = sizeof(desc);
            desc.guidApplication = MultiPlayerAppGuid;
            _DirectPlay.EnumSessions(
                desc, 0,
                [&](const DPSESSIONDESC2& session, uint32_t flags)
                {
                    if ((flags & DPESC_TIMEDOUT) == 0)
                    {
                        found = session;
                        foundOne = true;
                    }

                    return false;
                },
                DPENUMSESSIONS_AVAILABLE);
            host.Pump();
            SDL_Delay(5);
        }

        if (!foundOne)
        {
            return false;
        }

        _Instance = found.guidInstance;

        if (WhilePumping(host, [&] { return _DirectPlay.Open(found, DPOPEN_JOIN | DPOPEN_RETURNSTATUS); }) != DP_OK)
        {
            return false;
        }

        const DPNAME name{_Name, std::nullopt};
        const std::vector<uint8_t> card =
            _Card.has_value() ? MCJoinCard(*_Card, _Was, _Features, _Packages) : std::vector<uint8_t>();
        uint32_t id = 0;
        _Refusal.clear();

        if (WhilePumping(host, [&] { return _DirectPlay.CreatePlayer(id, name, card, 0); }) != DP_OK)
        {
            _Refusal = _DirectPlay.LastRefusal();
            _DirectPlay.Close();
            return false;
        }

        StartListening(id);

        if (pings)
        {
            Ping();
        }

        return true;
    }

    std::optional<MCMPMatchOptionsMessage> Guest::MatchOptions()
    {
        const std::lock_guard lock(_Mutex);
        return _MatchOptions;
    }

    uint32_t Guest::MatchFeatures()
    {
        const std::lock_guard lock(_Mutex);
        return _MatchFeatures;
    }

    std::optional<MCMPPlayersRulesMessage> Guest::PlayersRules()
    {
        const std::lock_guard lock(_Mutex);
        return _PlayersRules;
    }

    void Guest::SendRules(uint32_t hostId, uint32_t rules, uint32_t features)
    {
        MCMPPlayerRulesMessage message{};
        message.Header = PlainHeader(MCMPMessageType::PlayerRules);
        message.Value = static_cast<int32_t>(rules);
        message.Features = features;
        Send(hostId, message);
    }

    void Guest::SendChatLine(uint32_t to, std::string_view text, std::optional<MCChatKind> kind, bool toAll)
    {
        MCMPChatMessage chat{};
        chat.Header = PlainHeader(MCMPMessageType::Chat);
        chat.ToAll = toAll ? 1 : 0;
        const std::span<const uint8_t> header = LinkupBytes(chat);
        std::vector<uint8_t> message(header.begin(), header.end());
        message.insert(message.end(), text.begin(), text.end());
        message.push_back(0);

        if (kind.has_value())
        {
            message.push_back(MCChatTrailerMark);
            message.push_back(static_cast<uint8_t>(*kind));
        }

        SendBytes(to, message);
    }

    void Guest::SendDeploy(const MCDeployForce& force)
    {
        SendCounted(DPID_ALLPLAYERS, PackDeployForce(force));
    }

    void Guest::AnswerData(std::vector<uint8_t> answer)
    {
        const std::lock_guard lock(_Mutex);
        _DataAnswer = std::move(answer);
    }

    void Guest::Watch(MCMPMessageType type)
    {
        const std::lock_guard lock(_Mutex);
        _WatchedMessages.try_emplace(static_cast<uint16_t>(type));
    }

    std::vector<std::vector<uint8_t>> Guest::Watched(MCMPMessageType type)
    {
        std::vector<std::vector<uint8_t>> once;

        for (MCHeard& heard : Heard(type))
        {
            if (!heard.Again)
            {
                once.push_back(std::move(heard.Bytes));
            }
        }

        return once;
    }

    std::vector<MCHeard> Guest::Heard(MCMPMessageType type)
    {
        const std::lock_guard lock(_Mutex);
        const auto watched = _WatchedMessages.find(static_cast<uint16_t>(type));
        return watched != _WatchedMessages.end() ? watched->second : std::vector<MCHeard>();
    }

    std::vector<std::string> Guest::ChatHeard()
    {
        std::vector<std::string> lines;
        std::ranges::transform(Watched(MCMPMessageType::Chat), std::back_inserter(lines),
                               [](const std::vector<uint8_t>& message)
                               { return std::string(MessageText(message, sizeof(MCMPChatMessage))); });
        return lines;
    }

    void Guest::AskSeat(uint32_t to, std::string_view secret)
    {
        const MCOptionalRef<MCCoopSession> host = MCCoopSession::Current();
        REQUIRE(host.has_value());
        AskSeat(to, MCCoopSignedAsk(host->get().TableShown(), secret, _Name, Id()));
    }

    void Guest::SendCounted(uint32_t to, std::vector<uint8_t> message)
    {
        const uint8_t count = _Counted++;

        for (int32_t number = 0; number < MaxLinkupPlayers; number++)
        {
            SetLinkupSendCount(message, number, count);
        }

        SendBytes(to, message);
    }

    void Guest::Verify(uint32_t from, std::span<const uint8_t> message)
    {
        if (message.size() < sizeof(MCFIGuaranteedMessageHeader) || (LinkupHeaderOf(message) & FIMSG_GUARANTEED) == 0)
        {
            return;
        }

        const uint16_t type = ReadLinkupMessage<MCFIMessageHeader>(message).Type();

        if (type == static_cast<uint16_t>(MCLinkupMessageType::PlayerNumbers))
        {
            const auto numbers = ReadLinkupMessage<MCFIPlayerNumbersMessage>(message);
            const auto mine = std::ranges::find(numbers.PlayerIDs, Id());
            _Number =
                mine != numbers.PlayerIDs.end() ? static_cast<int32_t>(mine - numbers.PlayerIDs.begin()) : _Number;
        }

        if (type == static_cast<uint16_t>(MCMPMessageType::CoopSeats))
        {
            _Verifies = true;
        }

        if (_Number >= 0)
        {
            _ToVerify.push_back(LinkupSendCount(message, _Number));
        }

        if (!_Verifies)
        {
            return;
        }

        for (const uint8_t count : std::exchange(_ToVerify, {}))
        {
            MCFIVerifyMessage verify;
            verify.Header = LinkupHeader(MCLinkupMessageType::Verify);
            verify.Count = 1;
            std::ranges::fill(verify.Entries.front().SendCount, count);
            SendBytes(from, LinkupBytes(verify, verify.WireSize()));
        }
    }

    void Guest::SaySaveTaken(uint32_t from, std::span<const uint8_t> message)
    {
        if (message.size() < sizeof(MCFIMessageHeader) ||
            ReadLinkupMessage<MCFIMessageHeader>(message).Type() != static_cast<uint16_t>(MCMPMessageType::CoopSave))
        {
            return;
        }

        const std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);

        if (piece.has_value() && piece->Offset + piece->Bytes.size() == piece->Total &&
            _LastPieces.emplace(message.begin(), message.end()).second)
        {
            SendCounted(from,
                        MCCoopOrderMessage(
                            {.Number = 1, .Op = MCCoopOp::SaveTaken, .Name = std::to_string(piece->Head.Serial)}));
        }
    }

    void Guest::Take(uint32_t from, std::span<const uint8_t> message)
    {
        if (from != 0)
        {
            Verify(from, message);
        }

        Answer(from, message);
        SaySaveTaken(from, message);
        Keep(message);
        KeepWatched(from, message);
    }

    void Guest::KeepWatched(uint32_t from, std::span<const uint8_t> message)
    {
        if (message.size() < sizeof(MCFIGuaranteedMessageHeader))
        {
            return;
        }

        const std::lock_guard lock(_Mutex);
        const auto watched = _WatchedMessages.find(ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type());

        if (watched != _WatchedMessages.end())
        {
            const bool first = _WatchedTaken.emplace(message.begin(), message.end()).second;
            watched->second.push_back(
                {.From = from, .Bytes = std::vector<uint8_t>(message.begin(), message.end()), .Again = !first});
        }
    }

    void Guest::EachPass()
    {
        if (!_HoldAnswers)
        {
            for (const auto& [from, name] : std::exchange(_HeldInquiries, {}))
            {
                SendFileReport(from, name);
            }
        }

        const auto now = std::chrono::steady_clock::now();

        if (now >= _PingUntil.load() || now < _NextPing)
        {
            return;
        }

        _NextPing = now + PingEvery;
        MCFIPingMessage ping;
        ping.Header = LinkupHeader(MCLinkupMessageType::Ping);
        Send(DPID_ALLPLAYERS, ping);
    }

    void Guest::Answer(uint32_t from, std::span<const uint8_t> message)
    {
        constexpr size_t NameOffset = sizeof(MCFIGuaranteedMessageHeader);

        if (message.size() <= NameOffset)
        {
            return;
        }

        const uint16_t type = ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type();

        if (Counted(type, message))
        {
            return;
        }

        std::vector<uint8_t> taken(sizeof(from));
        std::memcpy(taken.data(), &from, sizeof(from));
        taken.insert(taken.end(), message.begin(), message.end());

        if (type == static_cast<uint16_t>(MCMPMessageType::SwitchScreen) && _Taken.insert(taken).second)
        {
            _SessionScreens++;
            return;
        }

        if ((type != static_cast<uint16_t>(MCMPMessageType::LoadMission) &&
             type != static_cast<uint16_t>(MCMPMessageType::FileInquiry)) ||
            !_Taken.insert(taken).second)
        {
            return;
        }

        if (type == static_cast<uint16_t>(MCMPMessageType::LoadMission))
        {
            _MissionsLoaded++;
            return;
        }

        const std::span<const uint8_t> rest = message.subspan(NameOffset);
        std::string name(rest.begin(), std::ranges::find(rest, uint8_t{0}));

        // Held (or after inquiries held): kept, answered in order once let go.
        if (_HoldAnswers || !_HeldInquiries.empty())
        {
            _HeldInquiries.emplace_back(from, std::move(name));
            return;
        }

        SendFileReport(from, name);
    }

    void Guest::SendFileReport(uint32_t from, const std::string& name)
    {
        MCMPFileNameMessage report{};
        report.Header = PlainHeader(MCMPMessageType::FileReport);
        report.Value = static_cast<int32_t>(_FileAnswer.load());
        std::vector<uint8_t> bytes(sizeof(report));
        std::memcpy(bytes.data(), &report, sizeof(report));
        bytes.insert(bytes.end(), name.begin(), name.end());
        bytes.push_back(0);
        {
            const std::lock_guard lock(_Mutex);
            bytes.insert(bytes.end(), _DataAnswer.begin(), _DataAnswer.end());
        }

        _DirectPlay.Send(Id(), from, 0, bytes);
    }

    void Guest::Keep(std::span<const uint8_t> message)
    {
        if (!_Kept.emplace(message.begin(), message.end()).second)
        {
            return;
        }

        if (message.size() >= sizeof(MCMPPlayersRulesMessage))
        {
            const auto players = ReadLinkupMessage<MCMPPlayersRulesMessage>(message);

            if (players.Type() == static_cast<uint16_t>(MCMPMessageType::PlayersRules))
            {
                const std::lock_guard lock(_Mutex);
                _PlayersRules = players;
                return;
            }
        }

        if (message.size() < sizeof(MCMPMatchOptionsMessage))
        {
            return;
        }

        const auto options = ReadLinkupMessage<MCMPMatchOptionsMessage>(message);

        if (options.Type() == static_cast<uint16_t>(MCMPMessageType::MatchOptions))
        {
            const std::lock_guard lock(_Mutex);
            _MatchOptions = options;
            _MatchFeatures = message.size() >= sizeof(MCMPMatchFeaturesMessage)
                                 ? ReadLinkupMessage<MCMPMatchFeaturesMessage>(message).Features
                                 : 0;
        }
    }

    bool Host::Open(std::string_view port, std::string name, std::string session, uint32_t flags, uint32_t places)
    {
        if (Connect(_DirectPlay, std::format(":{}", port)) != DP_OK)
        {
            return false;
        }

        // The admission runs on the listener, which owns the connection once it is open.
        _DirectPlay.SetAdmission(
            [this](std::string_view, std::span<const uint8_t> data, uint32_t) -> std::optional<std::string>
            {
                const std::lock_guard lock(_Mutex);
                _Cards.push_back(MCJoinCardRules(data));
                _CardsWas.push_back(MCJoinCardWas(data));
                return _RefuseWith;
            });
        DPSESSIONDESC2& desc = _Desc;
        desc.dwSize = sizeof(desc);
        desc.dwFlags = flags;
        desc.guidApplication = MultiPlayerAppGuid;
        desc.dwMaxPlayers = places;
        desc.SessionName = std::move(session);
        uint32_t id = 0;

        if (_DirectPlay.Open(desc, DPOPEN_CREATE | DPOPEN_RETURNSTATUS) != DP_OK ||
            _DirectPlay.CreatePlayer(id, DPNAME{std::move(name), std::nullopt}, {}, 0) != DP_OK)
        {
            return false;
        }

        if (_MakesGroups && !CreateGroups())
        {
            return false;
        }

        StartListening(id);
        return true;
    }

    void Host::SendSetup(uint32_t to)
    {
        MCMPPlayerSetupMessage message{};
        message.Header = GuaranteedHeader(MCMPMessageType::PlayerSetup);
        message.Tagger.SendCount.fill(1);
        message.AllPlayerGroupID = _Groups[0];
        message.InnerSphereGroupID = _Groups[1];
        message.ClanGroupID = _Groups[2];
        Send(to, message);
    }

    void Host::RefuseWith(std::string options)
    {
        const std::lock_guard lock(_Mutex);
        _RefuseWith = std::move(options);
    }

    std::vector<std::optional<uint32_t>> Host::Cards()
    {
        const std::lock_guard lock(_Mutex);
        return _Cards;
    }

    std::vector<std::optional<uint32_t>> Host::CardsWas()
    {
        const std::lock_guard lock(_Mutex);
        return _CardsWas;
    }

    std::vector<uint32_t> Host::Joined()
    {
        const std::lock_guard lock(_Mutex);
        return _Joined;
    }

    std::set<uint32_t> Host::SeatingGuests()
    {
        const std::lock_guard lock(_Mutex);
        return _SeatingGuests;
    }

    void Host::HandOn()
    {
        FinishSending();
        _DirectPlay.Leave();
    }

    void Host::SendJoinTeam(uint32_t to, uint32_t player, int8_t team, int8_t slot)
    {
        MCMPJoinTeamMessage message{};
        message.Header = PlainHeader(MCMPMessageType::JoinTeam);
        message.PlayerID = player;
        message.Team = team;
        message.Slot = slot;
        Send(to, message);
    }

    void Host::SendPrepareScenario(uint32_t to)
    {
        MCMPLongMessage message{};
        message.Header = PlainHeader(MCMPMessageType::PrepareScenario);
        Send(to, message);
    }

    void Host::SendNumbers(uint32_t to, std::span<const uint32_t> players)
    {
        MCFIPlayerNumbersMessage message{};
        message.Header = LinkupHeader(MCLinkupMessageType::PlayerNumbers, FIMSG_GUARANTEED);
        REQUIRE(players.size() <= message.PlayerIDs.size());
        std::ranges::copy(players, message.PlayerIDs.begin());
        const auto server = std::ranges::find(message.PlayerIDs, Id());
        REQUIRE(server != message.PlayerIDs.end());
        message.ServerNumber = static_cast<uint8_t>(server - message.PlayerIDs.begin());
        Send(to, message);
    }

    void Host::SendTechBase(uint32_t to, int8_t team, int8_t techBase)
    {
        SendTwoLongs(to, MCMPMessageType::TechbaseChange, team, techBase);
    }

    void Host::SendFileInquiry(uint32_t to, std::string_view name)
    {
        struct Inquiry
        {
            MCFIGuaranteedMessageHeader Header{};
            std::array<char, MaxMissionName> Name{};
        } message;

        message.Header.Header = PlainHeader(MCMPMessageType::FileInquiry);
        std::ranges::copy(name.substr(0, MaxMissionName - 1), message.Name.begin());
        Send(to, message);
    }

    std::set<std::pair<std::string, uint32_t>> Host::FileReports()
    {
        const std::lock_guard lock(_Mutex);
        return _FileReports;
    }

    std::map<std::string, std::vector<uint8_t>> Host::DataAnswers()
    {
        const std::lock_guard lock(_Mutex);
        return _DataAnswers;
    }

    bool Host::CreateGroups()
    {
        for (size_t group = 0; group < GroupNames.size(); group++)
        {
            if (_DirectPlay.CreateGroup(_Groups.at(group), DPNAME{std::string(GroupNames.at(group)), std::nullopt}, {},
                                        0) != DP_OK)
            {
                return false;
            }
        }

        return true;
    }

    void Host::SendTwoLongs(uint32_t to, MCMPMessageType type, int32_t value1, int32_t value2)
    {
        MCMPTwoLongMessage message{};
        message.Header = PlainHeader(type);
        message.Value1 = value1;
        message.Value2 = value2;
        Send(to, message);
    }

    void Host::SendName(uint32_t to, MCMPMessageType type, std::string_view name)
    {
        struct Named
        {
            MCMPFileNameMessage Header{};
            std::array<char, MaxMissionName> Name{};
        } message;

        message.Header.Header = PlainHeader(type);
        std::ranges::copy(name.substr(0, MaxMissionName - 1), message.Name.begin());
        Send(to, message);
    }

    void Host::Take(uint32_t from, std::span<const uint8_t> message)
    {
        if (from == DPID_SYSMSG && message.size() >= sizeof(DPMSG_CREATEPLAYERORGROUP))
        {
            const auto created = ReadLinkupMessage<DPMSG_GENERIC>(message);

            if (created.dwType == DPSYS_CREATEPLAYERORGROUP)
            {
                const std::lock_guard lock(_Mutex);
                _Joined.push_back(ReadLinkupMessage<DPMSG_CREATEPLAYERORGROUP>(message).dpId);
            }

            return;
        }

        if (message.size() >= sizeof(MCFIGuaranteedMessageHeader))
        {
            const uint16_t type = ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type();

            if (type == static_cast<uint16_t>(MCMPMessageType::SeatsInPlace))
            {
                const std::lock_guard lock(_Mutex);
                _SeatingGuests.insert(from);
                return;
            }

            if (type == static_cast<uint16_t>(MCMPMessageType::FileReport) &&
                message.size() > sizeof(MCMPFileNameMessage))
            {
                const std::span<const uint8_t> name = message.subspan(sizeof(MCMPFileNameMessage));
                const auto value = static_cast<uint32_t>(ReadLinkupMessage<MCMPFileNameMessage>(message).Value);
                const auto end = std::ranges::find(name, uint8_t{0});
                const std::string file(name.begin(), end);
                const std::lock_guard lock(_Mutex);
                _FileReports.emplace(file, value);
                _DataAnswers.insert_or_assign(
                    file, std::vector<uint8_t>(end != name.end() ? std::next(end) : end, name.end()));
                return;
            }

            Counted(type, message);
        }
    }

    void Host::EachPass()
    {
        _HasSuccessor = _DirectPlay.HasSuccessor();
        const Admit wanted = _AdmitWanted.exchange(Admit::AsIs);

        if (wanted == Admit::AsIs)
        {
            return;
        }

        if (wanted == Admit::Close)
        {
            _Desc.dwFlags |= DPSESSION_NEWPLAYERSDISABLED;
        }
        else
        {
            _Desc.dwFlags &= ~DPSESSION_NEWPLAYERSDISABLED;
        }

        _DirectPlay.SetSessionDesc(_Desc, 0);
    }

    bool TeamsAre(const std::set<uint32_t>& team1, const std::set<uint32_t>& team2)
    {
        const MCMultiPlayer& game = *MultiPlayer();
        const auto has = [&game](uint32_t groupId, const std::set<uint32_t>& players)
        {
            const std::shared_ptr<MCFidpGroup> group = game.SessionManager->GetGroup(groupId);
            return group != nullptr && std::set(group->Players.begin(), group->Players.end()) == players;
        };

        return has(game.InnerSphereGroupID, team1) && has(game.ClanGroupID, team2);
    }

    std::vector<std::string> DescribedMessages(const std::vector<std::vector<uint8_t>>& messages,
                                               std::span<const MCNamedId> ids, uint32_t idBase, const _GUID& instance)
    {
        constexpr uint32_t HighWord = 0xffff0000u;
        std::vector<std::string> lines;

        for (const std::vector<uint8_t>& message : messages)
        {
            const MCFIMessageHeader header = ReadLinkupMessage<MCFIMessageHeader>(message);
            std::string line = std::format("{}:", header.Type());
            // A guaranteed message's send counters count the link's messages too (latencies, timed by the clock).
            const size_t countersEnd =
                (header.Header & FIMSG_GUARANTEED) != 0 ? sizeof(MCFIGuaranteedMessageHeader) : sizeof(header);

            const auto sessionAt = [&](size_t from)
            {
                return from + sizeof(instance) <= message.size() &&
                       std::memcmp(message.data() + from, &instance, sizeof(instance)) == 0;
            };

            for (size_t at = 0; at < message.size();)
            {
                if (at >= sizeof(header) && at < countersEnd)
                {
                    line += " ..";
                    at++;
                    continue;
                }

                if (sessionAt(at))
                {
                    line += " {session}";
                    at += sizeof(instance);
                    continue;
                }

                uint32_t value = 0;

                // Nor is an id read across the counters (they'd read as one when they match an id's high word), nor
                // into the session's random bytes.
                if (at + sizeof(value) > message.size() || (at < countersEnd && at + sizeof(value) > sizeof(header)) ||
                    std::ranges::any_of(std::views::iota(size_t{1}, sizeof(value)),
                                        [&](size_t ahead) { return sessionAt(at + ahead); }))
                {
                    line += std::format(" {:02x}", message[at]);
                    at++;
                    continue;
                }

                std::memcpy(&value, message.data() + at, sizeof(value));
                const auto named =
                    std::ranges::find_if(ids, [value](const MCNamedId& id) { return id.first == value; });

                if (named != ids.end())
                {
                    line += std::format(" {{{}}}", named->second);
                    at += sizeof(value);
                    continue;
                }

                if ((value & HighWord) == (idBase & HighWord))
                {
                    line += std::format(" {{id {}}}", value & ~HighWord);
                    at += sizeof(value);
                    continue;
                }

                line += std::format(" {:02x}", message[at]);
                at++;
            }

            lines.push_back(std::move(line));
        }

        return lines;
    }

    std::vector<uint16_t> RecordedTypes(const std::vector<std::vector<uint8_t>>& messages)
    {
        std::vector<uint16_t> types;

        for (const std::vector<uint8_t>& message : messages)
        {
            types.push_back(ReadLinkupMessage<MCFIMessageHeader>(message).Type());
        }

        return types;
    }

    uint64_t LinesDigest(std::span<const std::string> lines)
    {
        constexpr uint64_t Basis = 0xcbf29ce484222325ull;
        constexpr uint64_t Prime = 0x100000001b3ull;
        uint64_t digest = Basis;

        for (const std::string& line : lines)
        {
            for (const char c : line + "\n")
            {
                digest = (digest ^ static_cast<uint8_t>(c)) * Prime;
            }
        }

        return digest;
    }

    void IntoRoom(const Guest& guest)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        REQUIRE(SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
        REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, guest.Id()));
        REQUIRE(SettleUntil([&guest] { return RoomShows(guest.Id()) && guest.SessionScreens() > 0; }));
    }

    void CheckRecorded(Guest& guest, std::span<const MCNamedId> ids, uint32_t idBase, const _GUID& instance,
                       std::span<const uint16_t> types, uint64_t digest)
    {
        const std::vector<std::vector<uint8_t>> recorded = guest.Recorded();
        const std::vector<std::string> lines = DescribedMessages(recorded, ids, idBase, instance);
        const std::vector<uint16_t> took = RecordedTypes(recorded);
        const uint64_t tookDigest = LinesDigest(lines);
        CHECK(std::ranges::equal(took, types));
        CHECK_EQ(tookDigest, digest);

        if (std::ranges::equal(took, types) && tookDigest == digest)
        {
            return;
        }

        std::string typesLine;

        for (const uint16_t type : took)
        {
            typesLine += std::format("{}, ", type);
        }

        std::cout << std::format("  recorded {} messages, digest {:#018x}, types {{{}}}:\n", lines.size(), tookDigest,
                                 typesLine);

        for (const std::string& line : lines)
        {
            std::cout << "    " << line << "\n";
        }
    }

    PeerProcess::~PeerProcess()
    {
        if (_End.valid())
        {
            Passed();
        }
    }

    bool PeerProcess::Passed(bool always)
    {
        const auto [passed, output] = _End.get();

        if (!passed || always)
        {
            std::cout << "  " << _Who << "'s process:\n" << output;
        }

        return passed;
    }

    std::shared_ptr<MCMultiPlayer> HostMatch(std::string_view port, std::string_view name, std::string_view session,
                                             int32_t places)
    {
        auto game = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(game);
        game->Start();
        game->SessionManager->ConnectTcp(std::format(":{}", port));
        REQUIRE_EQ(game->CreateSession(session, name, places), 0);
        game->CheckInId = 0;
        return game;
    }

    bool HostLobbyRoom(std::string_view port, std::initializer_list<std::reference_wrapper<Guest>> guests)
    {
        if (!MCTestGame::StartLobby(std::format("-host -port {} -player BOB", port)) || MultiPlayer() == nullptr ||
            MultiPlayer()->SessionManager->DirectPlay == nullptr || !OnScreen(MCMenuScreens::Room()))
        {
            return false;
        }

        for (Guest& guest : guests)
        {
            if (!guest.Join(*MultiPlayer()->SessionManager->DirectPlay, std::format("127.0.0.1:{}", port)))
            {
                return false;
            }
        }

        const bool shown = SettleUntil(
            [&guests]
            {
                return std::ranges::all_of(guests, [](const Guest& guest) { return RoomShows(guest.Id()); }) &&
                       std::ranges::all_of(guests, [](const Guest& guest) { return guest.SessionScreens() > 0; });
            });
        Settle();
        return shown && OnScreen(MCMenuScreens::Room());
    }

    namespace
    {
        /// <summary>A frame's length (seconds) while a player leaves at START, and after.</summary>
        constexpr float PlanningFrame = 1.0f / 60.0f;

        /// <summary>Whether <paramref name="directPlay"/>'s session has player <paramref name="id"/>.</summary>
        bool HasPlayer(MCDirectPlay& directPlay, uint32_t id)
        {
            bool has = false;
            directPlay.EnumPlayers(
                [&has, id](uint32_t player, uint32_t, const DPNAME&, uint32_t)
                {
                    has = has || player == id;
                    return !has;
                },
                0);
            return has;
        }

        /// <summary>
        /// Player <paramref name="id"/>'s <paramref name="leave"/>, read before the briefing shows: no frame passes, nor
        /// the change to the briefing with it, until the network has brought it.
        /// </summary>
        void ReadBeforeBriefing(uint32_t id, const std::function<void()>& leave)
        {
            MCSessionManager& manager = *MultiPlayer()->SessionManager;
            MCDirectPlay& directPlay = *manager.DirectPlay;
            REQUIRE(MultiPlayer()->InLogistics);
            REQUIRE(!MCCampaignMenu::Shown());
            leave();
            const auto deadline = std::chrono::steady_clock::now() + AnswerWait;

            while (HasPlayer(directPlay, id))
            {
                REQUIRE(std::chrono::steady_clock::now() < deadline);
                SDL_Delay(1);
                directPlay.Pump();
            }

            while (manager.GetPlayer(id) != nullptr)
            {
                REQUIRE(!MCCampaignMenu::Shown());
                MCTestGame::RunFrame(PlanningFrame);
            }

            REQUIRE(!MCCampaignMenu::Shown());
        }
    }

    void PlanFromRoom(int32_t myTeam, std::span<const MCRoomPlace> guests, std::string_view mission,
                      const std::function<void(MCRoomScreen&)>& inRoom, const std::function<void()>& onTheWay)
    {
        const uint32_t sameData = MCMissionDataHash(GamePath(SavePath, mission, ".mpk"));
        REQUIRE(sameData != 0);
        MCRoomModel& room = GlobalLog()->Room;
        room.AssignPlayer(MultiPlayer()->SessionManager->MyPlayerID, myTeam, 0, false);

        for (const MCRoomPlace& place : guests)
        {
            Guest& guest = place.Player;
            guest.AnswerFiles(sameData);
            room.AssignPlayer(guest.Id(), place.Team, place.Slot, false);
        }

        room.LoadMission(mission);
        REQUIRE(SettleUntil(
            [&]
            {
                return std::ranges::all_of(guests, [](const MCRoomPlace& place)
                                           { return place.Player.get().MissionsLoaded() == 1; }) &&
                       DialogText().empty();
            }));
        Settle();
        const MCGuiHandle<MCRoomScreen> remade = RoomScreen();
        REQUIRE(remade);
        REQUIRE(remade->Seen().CanBegin);

        if (inRoom)
        {
            inRoom(*remade);
        }

        remade->PressBegin();

        if (onTheWay)
        {
            onTheWay();
        }

        REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown(); }));
    }

    void SendCheckIn(Guest& guest, uint32_t hostId, MCMPMessageType type, int32_t number)
    {
        MCMPPlayerCheckInMessage message{};
        message.Header = PlainHeader(type);
        message.CheckInId = static_cast<int8_t>(number);
        guest.SendTo(hostId, message);
    }

    MCDeployForce DeployForceOf(const MCLogMech& model, int32_t team, size_t slot, uint8_t pilot)
    {
        constexpr int32_t VariantBits = 3;
        MCDeployForce force{.IsMech = true,
                            .ClanSide = team == MCRoomModel::Team2,
                            .NameVariant = static_cast<uint8_t>(model.NameVariant & VariantBits),
                            .Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                            .Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots),
                            .NameIndex = static_cast<uint8_t>(model.NameIndex),
                            .PilotNameIndex = pilot};

        for (const std::shared_ptr<MCLogInventoryItem>& item : model.Inventory->Items)
        {
            force.Items.insert(force.Items.end(), item->Stats.size(), item->MasterID);
        }

        return force;
    }

    MCTacticalOrder MoveOrder(const MCVector3D& goal)
    {
        const MCWayPathPoint point{goal, false};
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        return order;
    }

    void SendMoveOrder(Guest& guest, int8_t player, std::span<const int32_t> slots, const MCVector3D& goal,
                       uint8_t flags)
    {
        MCTacticalOrder order = MoveOrder(goal);

        for (const int32_t slot : slots)
        {
            order.SetGroupFlag(slot, true);
        }

        order.Pack();
        MCMPPlayerOrderMessage message{};
        message.Header = PlainHeader(MCMPMessageType::PlayerOrder);
        message.CheckInId = player;
        message.Flags = flags;
        message.OrderParam1 = std::bit_cast<uint32_t>(goal.X);
        message.OrderParam2 = std::bit_cast<uint32_t>(goal.Y);
        message.PackedOrder = {order.Data[0], order.Data[1]};
        guest.SendTo(MultiPlayer()->SessionManager->MyPlayer()->Id, message);
    }

    void GoneBeforeBriefing(Guest& player)
    {
        ReadBeforeBriefing(player.Id(), [&player] { player.Leave(); });
    }

    void GoneBeforeBriefing(Host& host)
    {
        ReadBeforeBriefing(host.Id(), [&host] { host.HandOn(); });
    }

    void PlanningGoesOn()
    {
        constexpr float PastMessage = 6.0f;
        CHECK_EQ(DialogText(), std::string());

        for (float seconds = 0.0f; seconds < PastMessage; seconds += PlanningFrame)
        {
            MCTestGame::RunFrame(PlanningFrame);
        }

        REQUIRE(InSession());
        CHECK_EQ(DialogText(), std::string());
        CHECK(MCCampaignMenu::Shown());
    }

    bool JoinSeatingInPlace(Guest& guest, std::string_view address, bool untilShown)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;

        if (!guest.Join(*manager.DirectPlay, address, false) ||
            !SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }))
        {
            return false;
        }

        guest.SendRules(manager.MyPlayerID, MCMatchRule::Supported);
        guest.SendSeatsInPlace(manager.MyPlayerID);

        if (!SettleUntil([&] { return manager.GetPlayer(guest.Id())->SeatsInPlace; }))
        {
            return false;
        }

        guest.Ping();

        if (!untilShown)
        {
            return true;
        }

        const bool shown = SettleUntil([&] { return RoomShows(guest.Id()); });
        Settle();
        return shown;
    }

    std::unique_ptr<Guest> JoinOnTeam(std::string_view name, std::string_view address, int8_t team, int8_t slot)
    {
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);
        guest->VerifyMessages();
        REQUIRE(guest->Join(*MultiPlayer()->SessionManager->DirectPlay, address));
        REQUIRE(SettleUntil([&guest] { return RoomShows(guest->Id()); }));
        GlobalLog()->Room.AssignPlayer(guest->Id(), team, slot, false);
        Settle();
        return guest;
    }

    std::string CoopSecretFor(size_t seat)
    {
        return std::format("{:0{}}", seat, MCRandomIdDigits);
    }

    MCCoopCampaign OwnCoopCampaign(std::string_view name, uint32_t player)
    {
        MCCoopCampaign campaign;
        campaign.Id = MCRandomId();
        REQUIRE(campaign.Seat(MCCoopSeatKey(campaign.Id), name, player).has_value());
        return campaign;
    }

    std::string KeepCoopCopy(MCSaves::MCCampaign campaign, std::span<const std::string_view> names, int32_t mission,
                             std::span<const std::string> copies)
    {
        // The other seats' players.
        constexpr uint32_t FirstPlayer = 11;
        MCCoopCampaign kept;
        kept.Id = MCRandomId();

        for (size_t seat = 0; seat < names.size(); seat++)
        {
            const std::string key = seat < copies.size() && !copies[seat].empty() ? MCCoopSeatKey(kept.Id, copies[seat])
                                    : seat == 0 ? MCCoopSeatKey(kept.Id)
                                                : MCCoopSeatKey(kept.Id, CoopSecretFor(seat));
            REQUIRE_EQ(kept.Seat(key, names[seat], FirstPlayer + static_cast<uint32_t>(seat)), std::optional(seat));
        }

        REQUIRE(kept.DealStart(MCSaves::StartFileOf(campaign)));
        // Its image is the game's at the copy's mission.
        kept.Mission = mission;
        GlobalLog()->CurrentMission = mission;
        const std::expected<std::vector<uint8_t>, std::string> image = kept.Image();
        REQUIRE(image.has_value());
        REQUIRE_EQ(MCCoopCampaign::KeepCopy(*image), MCCoopKept::Kept);
        GlobalLog()->CurrentMission = -1;
        return kept.Id;
    }

    std::filesystem::path CoopCopyFile(std::string_view id)
    {
        return MCFileSystem::ResolveWrite(GamePath(SavePath, id, MCCoopCampaign::CopyExtension));
    }

    void BlockCoopCopy(std::string_view id)
    {
        const std::filesystem::path copy = CoopCopyFile(id);

        if (std::filesystem::exists(copy))
        {
            std::filesystem::rename(copy, copy.string() + std::string(BlockedCopySuffix));
        }

        REQUIRE(std::filesystem::create_directory(copy));
    }

    void UnblockCoopCopy(std::string_view id)
    {
        const std::filesystem::path copy = CoopCopyFile(id);
        const std::filesystem::path held = copy.string() + std::string(BlockedCopySuffix);
        REQUIRE(std::filesystem::remove(copy));

        if (std::filesystem::exists(held))
        {
            std::filesystem::rename(held, copy);
        }
    }

    void CoopFramesShot(std::string_view name)
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, CoopFramesWindow.Width, CoopFramesWindow.Height));
        Settle();
        std::cout << std::format("  {}: {}\n", name, MCMenusPictures::WindowNow(*display, name));
    }

    void KeepCoopCopies(size_t count, std::span<const std::string_view> names)
    {
        for (size_t copy = 0; copy < count; copy++)
        {
            KeepCoopCopy(MCSaves::MCCampaign::Original, names, static_cast<int32_t>(copy + 1));
        }
    }

    void CheckLongCoopList(const MCRmlScreen& screen, size_t rows, const std::function<void()>& settle)
    {
        // How far a row may lie past the list's room and still show whole (RmlUi's layout is floats).
        constexpr float Slack = 0.5f;
        // The wheel turned a notch up, at a frame of the game's 15 a second.
        constexpr int32_t NotchUp = 1;
        constexpr float Frame = 1.0f / 15.0f;
        Rml::Element* list = ElementOf(screen, CoopListId);
        REQUIRE(list != nullptr);
        Rml::Element* fade = list->GetNextSibling();
        REQUIRE((fade != nullptr && fade->IsClassSet("fade")));
        Rml::Element* well = list->GetParentNode();
        REQUIRE(well != nullptr);
        Rml::Element* column = well->GetParentNode();
        REQUIRE(column != nullptr);
        const auto top = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).y; };
        const auto foot = [&top](Rml::Element& element)
        { return top(element) + element.GetBox().GetSize(Rml::BoxArea::Border).y; };
        const auto picked = [list] { return list->QuerySelector(".coop-row.picked"); };
        const auto pickedInView = [&]
        {
            Rml::Element* row = picked();
            const float roomTop = top(*list) + list->GetClientTop();
            return row != nullptr && top(*row) >= roomTop - Slack &&
                   foot(*row) <= roomTop + list->GetClientHeight() + Slack;
        };

        Rml::ElementList shown;
        list->GetElementsByClassName(shown, "coop-row");
        std::erase_if(shown, [](Rml::Element* row) { return !row->IsVisible(); });
        REQUIRE(rows > CoopListRows);
        REQUIRE_EQ(shown.size(), rows);
        const float row = shown.front()->GetBox().GetSize(Rml::BoxArea::Margin).y;
        CHECK(std::abs(list->GetClientHeight() - row * static_cast<float>(CoopListRows)) <= Slack);
        CHECK(list->GetScrollHeight() > list->GetClientHeight() + Slack);
        // The rail takes its room at the list's right.
        CHECK(list->GetClientWidth() < list->GetBox().GetSize(Rml::BoxArea::Padding).x);
        CHECK(foot(*well) <= foot(*column) + Slack);

        if (Rml::Element* next = well->GetNextSibling(); next != nullptr)
        {
            CHECK(foot(*well) <= top(*next) + Slack);
        }

        CHECK_EQ(list->GetScrollTop(), 0.0f);
        CHECK(fade->IsVisible());
        REQUIRE(picked() == shown.front());

        for (size_t at = 1; at < rows; at++)
        {
            MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
            settle();
            const MCTest::Scope scope{std::format("row {}", at)};
            CHECK(picked() == shown[at]);
            CHECK(pickedInView());
        }

        CHECK(list->GetScrollTop() + list->GetClientHeight() >= list->GetScrollHeight() - Slack);
        CHECK(!fade->IsVisible());

        const float scrolled = list->GetScrollTop();
        const Rml::Vector2f middle =
            list->GetAbsoluteOffset(Rml::BoxArea::Border) + list->GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
        MCScreenInput::PixelMove(middle.x, middle.y, Frame);
        MCScreenInput::RealWheel(NotchUp);
        settle();
        CHECK(list->GetScrollTop() < scrolled);
        CHECK(fade->IsVisible());
    }
}
