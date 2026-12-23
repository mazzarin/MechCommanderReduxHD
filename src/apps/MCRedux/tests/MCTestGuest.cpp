#include "stdafx.h"
#include "MCTestGuest.h"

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
    }

    bool Peer::Sending()
    {
        const std::lock_guard lock(_Mutex);
        return !_ToSend.empty();
    }

    void Peer::SendWaiting()
    {
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> messages;

        {
            const std::lock_guard lock(_Mutex);
            messages.swap(_ToSend);
        }

        for (const auto& [to, bytes] : messages)
        {
            _DirectPlay.Send(_Id, to, 0, bytes);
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
            _Card.has_value() ? MCJoinCard(*_Card, _Was, _Features) : std::vector<uint8_t>();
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

    void Guest::SendChat(uint32_t to, std::string_view text, std::optional<MCChatKind> kind)
    {
        constexpr size_t MostText = 0xff;

        struct Said
        {
            MCMPChatMessage Chat{};
            std::array<uint8_t, MostText + 1 + MCChatTrailerSize> Text{};
        } message;

        message.Chat.Header = PlainHeader(MCMPMessageType::Chat);
        message.Chat.ToAll = 1;
        const std::string_view said = text.substr(0, MostText);
        std::ranges::copy(said, message.Text.begin());

        if (kind.has_value())
        {
            message.Text[said.size() + 1] = MCChatTrailerMark;
            message.Text[said.size() + 2] = static_cast<uint8_t>(*kind);
        }

        Send(to, message);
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
        const std::lock_guard lock(_Mutex);
        const auto watched = _WatchedMessages.find(static_cast<uint16_t>(type));
        return watched != _WatchedMessages.end() ? watched->second : std::vector<std::vector<uint8_t>>();
    }

    void Guest::RecordAll(std::optional<uint32_t> from)
    {
        _RecordedFrom = from.value_or(0);
        _Recording = true;
    }

    std::vector<std::vector<uint8_t>> Guest::Recorded()
    {
        const std::lock_guard lock(_Mutex);
        return _Recorded;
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

    void Guest::VerifyInCoop(uint32_t from, std::span<const uint8_t> message)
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

        _InCoop = _InCoop || type == static_cast<uint16_t>(MCMPMessageType::CoopSeats);

        if (_Number >= 0)
        {
            _ToVerify.push_back(LinkupSendCount(message, _Number));
        }

        if (!_InCoop)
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
            VerifyInCoop(from, message);
        }

        Answer(from, message);
        SaySaveTaken(from, message);
        Keep(message);
        KeepWatched(message);
        KeepRecorded(from, message);
    }

    void Guest::KeepRecorded(uint32_t from, std::span<const uint8_t> message)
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

    void Guest::KeepWatched(std::span<const uint8_t> message)
    {
        if (message.size() < sizeof(MCFIGuaranteedMessageHeader))
        {
            return;
        }

        const std::lock_guard lock(_Mutex);
        const auto watched = _WatchedMessages.find(ReadLinkupMessage<MCFIGuaranteedMessageHeader>(message).Type());

        if (watched != _WatchedMessages.end() && _WatchedTaken.emplace(message.begin(), message.end()).second)
        {
            watched->second.emplace_back(message.begin(), message.end());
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

    void Host::SendNumbers(uint32_t to, std::initializer_list<uint32_t> players)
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

    void Step()
    {
        constexpr uint32_t NetworkMs = 3;
        SDL_Delay(NetworkMs);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    uint32_t Settle()
    {
        constexpr int32_t Frames = 30;

        for (int32_t frame = 0; frame < Frames; frame++)
        {
            Step();
        }

        return MCScreenInput::ScreenHash();
    }

    bool SettleUntil(const std::function<bool()>& done)
    {
        const auto deadline = std::chrono::steady_clock::now() + AnswerWait;

        while (!done())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }

            Step();
        }

        return true;
    }

    std::shared_ptr<MCFidpPlayer> PlayerNamed(std::string_view name)
    {
        for (const auto& player : MultiPlayer()->SessionManager->GetPlayers(nullptr))
        {
            if (player != nullptr && player->Name == name)
            {
                return player;
            }
        }

        return nullptr;
    }

    bool RoomShows(uint32_t id)
    {
        return GlobalLog()->Room.ShowsName(id);
    }

    bool RoomShowsReady(uint32_t id)
    {
        return RoomShows(id) && GlobalLog()->Room.ShownWithGameUp(id);
    }

    bool OnScreen(MCScreenFlow::MCScreenId screen)
    {
        return MCMenuScreens::Top() == screen;
    }

    bool InSession()
    {
        return MultiPlayer() != nullptr && MultiPlayer()->SessionManager->CurrentSession() != nullptr;
    }

    MCGuiHandle<MCGamesScreen> Games(MCGamesWhere where)
    {
        return MCGamesScreenOf(where);
    }

    bool OnGames(MCGamesWhere where)
    {
        const MCGuiHandle<MCGamesScreen> screen = MCGamesScreenOf(where);
        return screen && screen->Shown() && !MCScreenChange::HoldsInput();
    }

    bool OnLan()
    {
        return OnGames(MCGamesWhere::Lan);
    }

    bool OnInternet()
    {
        return OnGames(MCGamesWhere::Internet);
    }

    bool OnAccess()
    {
        return MCMainMenuScreens::Shown(MCMainPanel::Multiplayer) && !OnInternet() && !OnLan() &&
               !MCScreenChange::Running();
    }

    bool InRoom()
    {
        return MCMenuScreens::Top() == MCMenuScreens::Room() && RoomScreenShown();
    }

    Rml::Element* ElementOf(const MCRmlScreen& screen, const char* id)
    {
        const MCOptionalRef<Rml::ElementDocument> document = screen.Document();
        return document.has_value() ? document->get().GetElementById(id) : nullptr;
    }

    std::vector<Rml::Element*> RowsOf(const MCRmlScreen& screen, const char* id)
    {
        Rml::ElementList rows;

        if (Rml::Element* list = ElementOf(screen, id); list != nullptr)
        {
            list->GetElementsByClassName(rows, "list-row");
        }

        std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });
        return rows;
    }

    void PressDialogCancel()
    {
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressOther();
        Settle();
    }

    void RealClickOn(Rml::Element& element, uint8_t mouseButton)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Border) + element.GetBox().GetSize() / 2.0f;
        const float x = at.x / density;
        const float y = at.y / density;
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(&window);
        motion.motion.x = x;
        motion.motion.y = y;
        MCInput::HandleEvent(motion);
        Step();

        for (const bool down : {true, false})
        {
            SDL_Event button{};
            button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            button.button.windowID = SDL_GetWindowID(&window);
            button.button.button = mouseButton;
            button.button.down = down;
            button.button.clicks = 1;
            button.button.x = x;
            button.button.y = y;
            MCInput::HandleEvent(button);
            Step();
        }
    }

    void PressInRoom(const char* id)
    {
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        REQUIRE(room->Shown());
        Step();
        Rml::Element* element = ElementOf(*room, id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
        Settle();
    }

    MCMainMenuScreen& Panel(MCMainPanel panel)
    {
        const MCOptionalRef<MCMainMenuScreen> screen = MCMainMenuScreens::Screen(panel);
        REQUIRE(screen.has_value());
        return screen->get();
    }

    void ClickOn(MCMainPanel panel, const char* id)
    {
        Rml::Element* element = ElementOf(Panel(panel), id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
    }

    MCSoloScreen& SoloScreen()
    {
        const MCOptionalRef<MCSoloScreen> screen = MCSoloMenu::Screen();
        REQUIRE(screen.has_value());
        return screen->get();
    }

    bool OnSolo()
    {
        const MCOptionalRef<MCSoloScreen> screen = MCSoloMenu::Screen();

        if (!screen.has_value() || !screen->get().Shown() || MCScreenChange::Running())
        {
            return false;
        }

        const MCOptionalRef<MCRmlScreen> top = screen->get().Layer().Top();
        return top.has_value() && &top->get() == &screen->get();
    }

    void ClickSolo(const char* id)
    {
        Rml::Element* element = ElementOf(SoloScreen(), id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
    }

    void ChooseSolo(std::string_view name)
    {
        MCSoloScreen& solo = SoloScreen();
        const auto found = std::ranges::find(solo.Choices(), name, &MCSoloScreen::MCChoice::Name);
        REQUIRE(found != solo.Choices().end());
        solo.Choose(static_cast<int>(found - solo.Choices().begin()));
    }

    void PressInternet()
    {
        ClickOn(MCMainPanel::Multiplayer, "internet");
    }

    void PressLan()
    {
        ClickOn(MCMainPanel::Multiplayer, "lan");
    }

    std::string HostFrom(MCGamesScreen& screen)
    {
        screen.PressHost();
        REQUIRE(screen.HostWindow());
        MCHostWindow::MCHost host = screen.HostWindow()->Choices();
        host.MaxPlayers = HostedPlayers;
        screen.HostWindow()->SetChoices(host);
        screen.HostWindow()->PressHost();
        REQUIRE(SettleUntil(InRoom));
        return host.GameName;
    }

    void OpenLan()
    {
        MCMainMenuModel::SetNetworkForTests(true);
        MCMainMenuScreens::ShowNow(MCMainPanel::Multiplayer);
        const bool access = SettleUntil(OnAccess);
        MCMainMenuModel::SetNetworkForTests(std::nullopt);
        REQUIRE(access);
        PressLan();
        REQUIRE(SettleUntil(OnLan));
    }

    bool OnMainMenu()
    {
        return MCMainMenuScreens::MainOnTop() && !MCScreenChange::Running();
    }

    void RealType(std::string_view text)
    {
        const std::string typed(text);
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        event.text.text = typed.c_str();
        MCInput::HandleEvent(event);
        Step();
    }

    std::string DialogText()
    {
        return MCRmlDialogs::Shown() ? MCRmlDialogs::Dialog()->Said().Text : std::string();
    }

    void PressDialogOk()
    {
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressMain();
        Settle();
    }

    void HostOnLan(std::string_view player, std::string_view gameName, int32_t maxPlayers)
    {
        REQUIRE(OnLan());
        MCGamesScreen& lan = *Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(player));
        lan.PressHost();
        REQUIRE(lan.HostWindow());
        lan.HostWindow()->SetChoices({.GameName = std::string(gameName), .MaxPlayers = maxPlayers});
        lan.HostWindow()->PressHost();
    }

    void HostFromLan(std::string_view address, std::string_view player, std::string_view gameName, int32_t maxPlayers)
    {
        REQUIRE(OnLan());
        MultiPlayer()->SessionManager->ConnectTcp(std::string(address));
        HostOnLan(player, gameName, maxPlayers);
    }

    MCGamesScreen& ListOnLan(std::string_view port, std::string_view name)
    {
        REQUIRE(OnLan());
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.ConnectTcp(std::format("127.0.0.1:{}", port));
        MCGamesScreen& lan = *Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(name));
        REQUIRE(SettleUntil([&] { return !lan.Seen().Rows.empty(); }));
        return lan;
    }

    void JoinLanRow(MCGamesScreen& lan, int32_t row)
    {
        lan.PickRow(row);
        REQUIRE(lan.Seen().CanJoin);
        lan.PressJoin();
        REQUIRE(SettleUntil([] { return OnScreen(MCMenuScreens::Room()) && InSession(); }));
        Settle();
    }

    void JoinFromLan(std::string_view port, std::string_view name)
    {
        JoinLanRow(ListOnLan(port, name), 0);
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

        if (!SettleUntil([&] { return GlobalLog()->Room.SeatingGuests.contains(guest.Id()); }))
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

    void NewFromCampaigns(std::string_view package, MCSaves::MCCampaign campaign)
    {
        MCCampaignsMenu::Open();
        Settle();
        const MCOptionalRef<MCCampaignsScreen> screen = MCCampaignsMenu::Screen();
        REQUIRE(screen.has_value());
        const std::vector<MCMainMenuModel::MCCampaignEntry>& campaigns = screen->get().Campaigns();
        const auto found = std::ranges::find_if(campaigns, [&](const MCMainMenuModel::MCCampaignEntry& entry)
                                                { return entry.Package == package && entry.Campaign == campaign; });
        REQUIRE(found != campaigns.end());
        screen->get().Pick(static_cast<int>(found - campaigns.begin()));
        std::cout << std::format("  CAMPAIGNS: {} picked ({})\n", found->Name, found->Line());
        screen->get().PressNew();
        Settle();
    }
}
