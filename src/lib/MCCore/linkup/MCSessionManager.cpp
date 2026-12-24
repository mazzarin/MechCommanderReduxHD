#include "stdafx.h"
#include "linkup/MCSessionManager.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "lib/MCFatal.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCRegistrySettings.h"
#include "main/MCGameContext.h"
#include "main/MCLogistics.h"
#include "main/MCTelemetry.h"
#include "network/MCCoopListing.h"
#include "network/MCInternetGame.h"
#include "network/MCMcoApi.h"
#include "network/MCMcoBridge.h"
#include "network/MCMcoSeats.h"
#include "network/MCMultiPlayer.h"
#include "network/MCNameFilter.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCInput.h"
#include "platform/MCNetSwitch.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCSocket.h"
#include "platform/MCWin32Defs.h"

#include <charconv>

// The session manager's life, its connections, and the sessions, players and groups DirectPlay lists. The receive
// pass and guaranteed delivery are in MCSessionManagerReceive.cpp, the sends in MCSessionManagerSend.cpp, the players
// coming and going and the message handlers in MCSessionManagerPlayers.cpp.

bool LaunchedFromLobby = false;
MCLobbyLaunchArgs LobbyLaunchArgs;
int GFastestRoute = 0;

namespace
{
    using namespace MCDirectPlayGuids;

    /// <summary>How often, and how many times, a lobby's start tries to join its room.</summary>
    constexpr uint32_t LobbyJoinEveryMs = 500;
    constexpr int32_t LobbyJoinTries = 30;

    /// <summary>How often a lobby's internet game is moved along while it starts (the service, the link).</summary>
    constexpr uint32_t LobbyInternetEveryMs = 50;
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): how long MCO's launcher's game
    /// waits for our games service to take its battle, before hosting it on this computer alone. MCO's launcher waits
    /// 45 s for the game to host.
    /// </summary>
    constexpr std::chrono::milliseconds McoServiceWait{5000};
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): how long MCO's launcher's guest's game asks our games
    /// service for its match, and then how long its link and its join there may take, before it joins over MCO's relay.
    /// MCO's launcher waits 45 s in all for a guest's game to have joined over that relay, so that both, and that join
    /// after them, fit.
    /// </summary>
    constexpr std::chrono::milliseconds LauncherMatchWait{5000};
    constexpr std::chrono::milliseconds LauncherLinkWait{12000};
    /// <summary>
    /// Port-only (Redux HD): how long a launcher's match's two ways to its host are timed at most, how often their answers
    /// are looked for, and how much sooner ours must be to be played over: less isn't felt, and the match stays on MCO's
    /// relay.
    /// </summary>
    constexpr std::chrono::milliseconds RouteTimingWait{3000};
    constexpr uint32_t RouteTimingEveryMs = 1;
    constexpr double RouteGainMs = 30.0;

    /// <summary>The port in a launcher's address (":port", or "host:port"); none without one.</summary>
    std::optional<uint16_t> PortIn(std::string_view address)
    {
        const size_t colon = address.rfind(':');
        uint16_t port = 0;

        if (colon == std::string_view::npos)
        {
            return std::nullopt;
        }

        // All of it a port, as MCDirectPlay reads the address ("51000x" is none).
        const char* const end = address.data() + address.size();
        const auto [past, error] = std::from_chars(address.data() + colon + 1, end, port);

        if (error != std::errc{} || past != end || port == 0)
        {
            return std::nullopt;
        }

        return port;
    }

    /// <summary>Port-only (Redux HD): how often JoinSession moves its join along while it waits for the host's answers.</summary>
    constexpr uint32_t JoinWaitStepMs = 1;
    static_assert(MCSessionManager::JoinUnderWay == static_cast<int32_t>(DPERR_CONNECTING));

    /// <summary>Port (Redux HD): the room's chat when the service plays a public room by its code alone.</summary>
    constexpr std::string_view UnlistedFormat =
        "YOUR NETWORK ALREADY HAS {} PUBLIC GAMES, SO THIS ONE ISN'T LISTED. PLAYERS CAN JOIN WITH ITS CODE.";

    /// <summary>The enumeration flags GetSessions and Dial ask DirectPlay for.</summary>
    constexpr uint32_t EnumSessionFlags =
        DPENUMSESSIONS_AVAILABLE | DPENUMSESSIONS_ASYNC | DPENUMSESSIONS_PASSWORDREQUIRED | DPENUMSESSIONS_RETURNSTATUS;

    /// <summary>Port-only (Redux HD): how long the game's end waits between pumps of a goodbye's links (FinishGoodbye).</summary>
    constexpr std::chrono::milliseconds GoodbyePumpEvery{2};
    /// <summary>The first buffer a goodbye's messages are read into (and dropped); a bigger one grows it.</summary>
    constexpr size_t GoodbyeReadSize = 0x200;

    /// <summary>Takes in and drops what has come for <paramref name="directPlay"/>'s players.</summary>
    void DropReceived(MCDirectPlay& directPlay)
    {
        std::vector<uint8_t> buffer(GoodbyeReadSize);

        for (;;)
        {
            uint32_t from = 0;
            uint32_t to = 0;
            auto size = static_cast<uint32_t>(buffer.size());
            const uint32_t result = directPlay.Receive(from, to, DPRECEIVE_ALL, buffer, size);

            if (result == DPERR_BUFFERTOOSMALL)
            {
                buffer.resize(size);
                continue;
            }

            if (result != DP_OK)
            {
                return;
            }
        }
    }

    /// <summary>
    /// Waits up to <paramref name="ms"/> with the window kept responsive: false when the player gave up (Escape, or
    /// closing the window).
    /// </summary>
    bool KeepWaiting(uint32_t ms)
    {
        const bool open = MCInput::WaitMessage(ms);
        return open && (MCInput::GetAsyncKeyState(VK_ESCAPE) & 0x8001) == 0;
    }

    /// <summary>What the games service's own refusals say (MCServiceOwnText).</summary>
    constexpr std::string_view UpdateText = "Update to play online.";
    constexpr std::string_view TooManyText = "Too many tries. Wait a minute.";
    constexpr std::string_view CrowdedText = "Too many players on your network are in games.";
    constexpr std::string_view BannedText = "This copy is blocked from online games.";
}

MCRoomRefusal MCRoomRefusalOf(std::optional<MCServiceRefusal> refusal)
{
    switch (refusal.value_or(MCServiceRefusal::Unreachable))
    {
        case MCServiceRefusal::NoGame:
        case MCServiceRefusal::GameOver:
            return MCRoomRefusal::Gone;
        case MCServiceRefusal::Full:
            return MCRoomRefusal::Full;
        case MCServiceRefusal::InBattle:
            return MCRoomRefusal::Started;
        case MCServiceRefusal::Removed:
            return MCRoomRefusal::Removed;
        case MCServiceRefusal::Update:
            return MCRoomRefusal::Update;
        case MCServiceRefusal::Banned:
            return MCRoomRefusal::Banned;
        case MCServiceRefusal::TooManyTries:
            return MCRoomRefusal::TooManyTries;
        case MCServiceRefusal::Crowded:
            return MCRoomRefusal::Crowded;
        case MCServiceRefusal::HostAway:
        case MCServiceRefusal::PlaceGone:
        case MCServiceRefusal::Refused:
        case MCServiceRefusal::Unreachable:
            break;
    }

    return MCRoomRefusal::Unreached;
}

bool MCRefusalLasts(MCRoomRefusal refusal)
{
    return refusal != MCRoomRefusal::Gone && refusal != MCRoomRefusal::Full && refusal != MCRoomRefusal::Unreached;
}

std::optional<std::string_view> MCServiceOwnText(MCRoomRefusal refusal)
{
    switch (refusal)
    {
        case MCRoomRefusal::Update:
            return UpdateText;
        case MCRoomRefusal::Banned:
            return BannedText;
        case MCRoomRefusal::TooManyTries:
            return TooManyText;
        case MCRoomRefusal::Crowded:
            return CrowdedText;
        default:
            return std::nullopt;
    }
}

// ---- a host's goodbye ----------------------------------------------------------------------------------------------

namespace
{
    /// <summary>Port-only (SPEC-menus.md, "In the room"): a host's goodbye under way (LeaveAfterGoodbye).</summary>
    struct MCGoodbye
    {
        std::unique_ptr<MCDirectPlay> DirectPlay;
        /// <summary>The internet game the session's links ride, if it is one.</summary>
        std::unique_ptr<MCInternetGame> Internet;
        /// <summary>The players told, by id: the goodbye ends when none is left in the session.</summary>
        std::vector<uint32_t> Told;
        std::chrono::steady_clock::time_point Until;
    };

    /// <summary>The goodbye under way, and the DirectPlay objects its end closed whose joiners' links linger.</summary>
    struct MCGoodbyes
    {
        std::optional<MCGoodbye> Saying;
        std::vector<std::unique_ptr<MCDirectPlay>> Closed;
    };

    /// <summary>
    /// The process's goodbye, apart from any game: a way back to the main menu drops the game that said it. Made once
    /// and never destroyed: one the process ends with (a test's) is cut off with it, where a static's end would close
    /// its sockets after the statics they need had gone. On the game's thread only.
    /// </summary>
    MCGoodbyes& Goodbyes()
    {
        static MCNeverDestroyed<MCGoodbyes> goodbyes;
        return *goodbyes;
    }

    /// <summary>
    /// The goodbye ended now, as a host's leave that hands nothing on: its joiners told the session ends, their links
    /// held open until they've read it, unless they ride the internet game, which ends with it (its leaving waiting up to
    /// <paramref name="internetWait"/>).
    /// </summary>
    void EndGoodbye(std::chrono::milliseconds internetWait = {})
    {
        MCGoodbyes& goodbyes = Goodbyes();

        if (!goodbyes.Saying.has_value())
        {
            return;
        }

        MCGoodbye goodbye = std::move(*goodbyes.Saying);
        goodbyes.Saying.reset();
        goodbye.DirectPlay->Close();

        if (goodbye.DirectPlay->Lingering())
        {
            goodbyes.Closed.push_back(std::move(goodbye.DirectPlay));
        }

        if (goodbye.Internet != nullptr)
        {
            // Its MCO room goes with it (EndInternet's, for a game no longer the manager's): it stayed MCO's, its host's
            // seat in it, and kept the player out of every other MCO room.
            MCMcoSeats::Ended(*goodbye.Internet);
            goodbye.Internet->End(internetWait);
        }
    }

    /// <summary>The goodbye ended now if it rides an internet game (the sockets opened from now on would be its).</summary>
    void EndInternetGoodbye()
    {
        if (const std::optional<MCGoodbye>& saying = Goodbyes().Saying;
            saying.has_value() && saying->Internet != nullptr)
        {
            SDL_Log("MCSessionManager: a new connection ends the goodbye, whose internet game its sockets would ride");
            EndGoodbye();
        }
    }

    /// <summary>
    /// The goodbye moved along: its links tended, what came in dropped, the players gone noted; ended (its internet
    /// game's leaving waiting up to <paramref name="internetWait"/>) when none is left or its time is up.
    /// </summary>
    void PumpSaying(std::chrono::milliseconds internetWait)
    {
        std::optional<MCGoodbye>& saying = Goodbyes().Saying;

        if (!saying.has_value())
        {
            return;
        }

        MCGoodbye& goodbye = *saying;

        if (goodbye.Internet != nullptr)
        {
            goodbye.Internet->Update();
        }

        goodbye.DirectPlay->Pump();
        DropReceived(*goodbye.DirectPlay);
        std::vector<uint32_t> inSession;
        goodbye.DirectPlay->EnumPlayers(
            [&inSession](uint32_t id, uint32_t /*playerType*/, const DPNAME& /*name*/, uint32_t /*flags*/)
            {
                inSession.push_back(id);
                return true;
            },
            0);
        std::erase_if(goodbye.Told, [&inSession](uint32_t id) { return !std::ranges::contains(inSession, id); });

        if (goodbye.Told.empty())
        {
            SDL_Log("MCSessionManager: every player told has left; the goodbye ends");
            EndGoodbye(internetWait);
        }
        else if (std::chrono::steady_clock::now() >= goodbye.Until)
        {
            SDL_Log("MCSessionManager: not waiting longer for %zu players to leave; the goodbye ends",
                    goodbye.Told.size());
            EndGoodbye(internetWait);
        }
    }

    /// <summary>The links the goodbye's end closed, each dropped once its joiners have closed theirs.</summary>
    void PumpGoodbyeLinks()
    {
        std::vector<std::unique_ptr<MCDirectPlay>>& closed = Goodbyes().Closed;

        for (const std::unique_ptr<MCDirectPlay>& directPlay : closed)
        {
            directPlay->Pump();
        }

        std::erase_if(closed, [](const std::unique_ptr<MCDirectPlay>& directPlay) { return !directPlay->Lingering(); });
    }
}

bool MCSessionManager::SaysGoodbye()
{
    return Goodbyes().Saying.has_value();
}

bool MCSessionManager::GoodbyeLingers()
{
    const MCGoodbyes& goodbyes = Goodbyes();
    return goodbyes.Saying.has_value() || !goodbyes.Closed.empty();
}

void MCSessionManager::PumpGoodbye()
{
    PumpSaying({});
    PumpGoodbyeLinks();
}

void MCSessionManager::FinishGoodbye(std::chrono::milliseconds internetWait)
{
    while (GoodbyeLingers())
    {
        PumpSaying(internetWait);
        PumpGoodbyeLinks();
        std::this_thread::sleep_for(GoodbyePumpEvery);
    }
}

uint32_t MCSessionManager::TicksPerMs()
{
    return static_cast<uint32_t>(MCPort::PerformanceFrequency()) / 1000;
}

// ---- lifetime ------------------------------------------------------------------------------------------------------

MCSessionManager::MCSessionManager(const _GUID& appGUID) : _AppGuid(appGUID)
{
    CreateDirectPlayInterface();
    _ServerMessage.Header = LinkupHeader(MCLinkupMessageType::NewServer, FIMSG_GUARANTEED);
    _NextPingTime = static_cast<uint64_t>(MCPort::PerformanceCounter());
}

MCSessionManager::~MCSessionManager()
{
    std::scoped_lock lock(CriticalSection);
    // Port-only (SPEC-menus.md, "In the room"): a host's goodbye still under way goes on after this game (PumpGoodbye).
    // Port (Redux HD): an internet game ends here, while the network it's on is sure to be there.
    EndInternet();
    DestroyDirectPlayInterface();
}

void MCSessionManager::CreateDirectPlayInterface()
{
    // Port: CoCreateInstance(CLSID_DirectPlay, IID_IDirectPlay3A) becomes the port's stand-in, which can't fail.
    if (DirectPlay == nullptr)
    {
        DirectPlay = std::make_unique<MCDirectPlay>();
    }

    EnumerateConnections();
}

void MCSessionManager::DestroyDirectPlayInterface()
{
    LeaveSession();

    // Port-only (Redux HD): a host's closed session keeps its joiners' links open until they've read that it ends
    // (MCDirectPlay::Lingering): kept and pumped until then (PumpClosed), as destroying it would close them at once.
    if (DirectPlay != nullptr && DirectPlay->Lingering())
    {
        _Closed.push_back(std::move(DirectPlay));
    }

    DirectPlay.reset();
    CurrentConnection = MCNetProtocol::None;
}

void MCSessionManager::PumpClosed()
{
    PumpGoodbye();
    PumpClosedLinks();
}

void MCSessionManager::PumpClosedLinks()
{
    for (const std::unique_ptr<MCDirectPlay>& closed : _Closed)
    {
        closed->Pump();
    }

    std::erase_if(_Closed, [](const std::unique_ptr<MCDirectPlay>& closed) { return !closed->Lingering(); });
}

bool MCSessionManager::KeepsClosedLinks() const
{
    return !_Closed.empty();
}

void MCSessionManager::LeaveAfterGoodbye(std::vector<uint32_t> told, std::chrono::milliseconds wait)
{
    const std::shared_ptr<MCFidpSession> session = CurrentSession();

    if (session == nullptr || !IsHost || DirectPlay == nullptr || told.empty())
    {
        HandsOn = false;
        LeaveSession();
        return;
    }

    EndGoodbye();
    SDL_Log("MCSessionManager: leaving \"%s\"; its goodbye to %zu players goes on apart", session->Name.c_str(),
            told.size());
    // No one new comes in while it says goodbye: the LAN's searches (for available sessions) no longer list it, nor
    // does the service's list (its links kept).
    session->SessionDesc.dwFlags |= DPSESSION_NEWPLAYERSDISABLED;
    DirectPlay->SetSessionDesc(session->SessionDesc, 0);

    if (Internet != nullptr)
    {
        Internet->Unlist();
    }

    HandsOn = true;
    ForgetSession();
    Goodbyes().Saying = MCGoodbye{.DirectPlay = std::move(DirectPlay),
                                  .Internet = std::move(Internet),
                                  .Told = std::move(told),
                                  .Until = std::chrono::steady_clock::now() + wait};
    // As DestroyDirectPlayInterface leaves it, then a DirectPlay object for the next session.
    CurrentConnection = MCNetProtocol::None;
    CreateDirectPlayInterface();
}

// ---- message queues ------------------------------------------------------------------------------------------------

bool MCSessionManager::IsMyPlayer(const MCFidpPlayer& player) const
{
    return MyPlayer().get() == &player;
}

void MCSessionManager::AddMessageToEmptyQueue(std::shared_ptr<MCFidpMessage> msg)
{
    std::scoped_lock lock(_EmptyQueueLock);
    msg->Clear();
    _EmptyMessages.push_back(std::move(msg));
}

std::shared_ptr<MCFidpMessage> MCSessionManager::GetMessageFromEmptyQueue()
{
    std::scoped_lock lock(_EmptyQueueLock);

    // Port fix: a new message when the free queue is empty (the original's senders went on with the null they got).
    if (_EmptyMessages.empty())
    {
        return std::make_shared<MCFidpMessage>(MyPlayerID, 0x200);
    }

    std::shared_ptr<MCFidpMessage> msg = std::move(_EmptyMessages.front());
    _EmptyMessages.pop_front();
    return msg;
}

size_t MCSessionManager::FreeMessages()
{
    std::scoped_lock lock(_EmptyQueueLock);
    return _EmptyMessages.size();
}

std::shared_ptr<MCFidpMessage> MCSessionManager::CopyToFreeMessage(std::span<const uint8_t> message, uint32_t toID)
{
    std::shared_ptr<MCFidpMessage> msg = GetMessageFromEmptyQueue();
    msg->SetMessageBuffer(message);
    msg->ToID = toID;
    return msg;
}

namespace
{
    /// <summary>The bytes of <paramref name="value"/>.</summary>
    template <class T> std::vector<uint8_t> ValueBytes(const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        std::vector<uint8_t> bytes(sizeof(T));
        std::memcpy(bytes.data(), &value, sizeof(T));
        return bytes;
    }

    /// <summary>An address element holding a GUID.</summary>
    DPCOMPOUNDADDRESSELEMENT AddressGuid(const _GUID& type, const _GUID& value)
    {
        return DPCOMPOUNDADDRESSELEMENT{type, ValueBytes(value)};
    }

    /// <summary>An address element holding a string, null-terminated as DirectPlay's were.</summary>
    DPCOMPOUNDADDRESSELEMENT AddressText(const _GUID& type, std::string_view text)
    {
        std::vector<uint8_t> bytes(text.begin(), text.end());
        bytes.push_back(0);
        return DPCOMPOUNDADDRESSELEMENT{type, std::move(bytes)};
    }
}

// ---- connections ---------------------------------------------------------------------------------------------------

void MCSessionManager::EnumerateConnections()
{
    Assert(DirectPlay != nullptr, 0);
    Connections.clear();
    MCDirectPlay::EnumConnections(
        [this](const _GUID& serviceProvider, std::span<const uint8_t> connection, const DPNAME& name, uint32_t)
        {
            AddConnection(serviceProvider, connection, name);
            return true;
        },
        0);
}

MCNetProtocol MCSessionManager::ConnectionType(const _GUID& guid)
{
    constexpr std::array<std::pair<_GUID, MCNetProtocol>, 5> known = {{{DPSPGUID_TCPIP, MCNetProtocol::TcpIp},
                                                                       {DPSPGUID_IPX, MCNetProtocol::Ipx},
                                                                       {DPSPGUID_MODEM, MCNetProtocol::Modem},
                                                                       {DPSPGUID_SERIAL, MCNetProtocol::Serial},
                                                                       {DPSPGUID_LOBBY, MCNetProtocol::Lobby}}};

    for (const auto& [provider, protocol] : known)
    {
        if (MCSameGuid(guid, provider))
        {
            AvailableProtocols |= ProtocolBit(protocol);
            return protocol;
        }
    }

    return MCNetProtocol::None;
}

void MCSessionManager::AddConnection(const _GUID& serviceProvider, std::span<const uint8_t> connection,
                                     const DPNAME& name)
{
    auto protocol = std::make_unique<MCFidpNetworkProtocol>(name, connection);
    protocol->ProtocolType = ConnectionType(serviceProvider);
    Connections.push_back(std::move(protocol));
}

int32_t MCSessionManager::SetCurrentConnection(MCNetProtocol type)
{
    const auto found =
        std::ranges::find_if(Connections, [&](const auto& protocol) { return protocol->ProtocolType == type; });
    Assert(found != Connections.end(), 0);

    if (found == Connections.end())
    {
        return -1;
    }

    // Port-only (Redux HD): a goodbye riding an internet game ends first (the sockets opened from now on would be its).
    EndInternetGoodbye();
    McoMatch = false;
    // Port fix: recreating the DirectPlay object below re-enumerates the connections, which frees the data just found
    // (the original went on using it); a copy is kept.
    std::vector<uint8_t> copy = (*found)->ConnectionBuffer;
    copy.resize(std::max<size_t>(copy.size(), MCDirectPlay::ConnectionDataSize));

    if (CurrentConnection != MCNetProtocol::None)
    {
        DestroyDirectPlayInterface();
        CreateDirectPlayInterface();
    }

    const int32_t result = static_cast<int32_t>(DirectPlay->InitializeConnection(copy, 0));

    if (type != MCNetProtocol::Modem && result == 0)
    {
        GetSessions();
    }

    CurrentConnection = type;
    return result;
}

void MCSessionManager::ConnectIpx()
{
    SetCurrentConnection(MCNetProtocol::Ipx);
}

void MCSessionManager::ConnectTcp(std::string_view ipAddress)
{
    McoMatch = false;

    if (CurrentConnection == MCNetProtocol::TcpIp)
    {
        DestroyDirectPlayInterface();
        CreateDirectPlayInterface();
    }

    const std::array<DPCOMPOUNDADDRESSELEMENT, 2> elements = {AddressGuid(DPAID_ServiceProvider, DPSPGUID_TCPIP),
                                                              AddressText(DPAID_INet, ipAddress)};

    if (InitializeConnection(elements) == 0)
    {
        CurrentConnection = MCNetProtocol::TcpIp;
        _TcpAddress = std::string(ipAddress);
    }
}

int32_t MCSessionManager::ConnectModem(std::string_view phoneNumber, std::string_view modemName)
{
    std::vector<DPCOMPOUNDADDRESSELEMENT> elements{AddressGuid(DPAID_ServiceProvider, DPSPGUID_MODEM)};

    if (modemName.size() > 1)
    {
        elements.push_back(AddressText(DPAID_Modem, modemName));
    }

    elements.push_back(AddressText(DPAID_Phone, phoneNumber));
    const int32_t result = InitializeConnection(elements);

    if (result == 0)
    {
        CurrentConnection = MCNetProtocol::Modem;
    }

    return result;
}

int32_t MCSessionManager::ConnectComPort(uint32_t port, uint32_t baudRate, uint32_t stopBits, uint32_t parity,
                                         uint32_t flowControl)
{
    const std::array<uint32_t, 5> settings = {port, baudRate, stopBits, parity, flowControl};
    const std::array<DPCOMPOUNDADDRESSELEMENT, 2> elements = {
        AddressGuid(DPAID_ServiceProvider, DPSPGUID_SERIAL),
        DPCOMPOUNDADDRESSELEMENT{DPAID_ComPort, ValueBytes(settings)}};
    const int32_t result = InitializeConnection(elements);

    if (result == 0)
    {
        CurrentConnection = MCNetProtocol::Serial;
        GetSessions();
    }

    return result;
}

int32_t MCSessionManager::InitializeConnection(std::span<const DPCOMPOUNDADDRESSELEMENT> elements)
{
    EndInternetGoodbye();

    if (CurrentConnection != MCNetProtocol::None)
    {
        DestroyDirectPlayInterface();
        CreateDirectPlayInterface();
    }

    // Port: the original made a DirectPlay lobby object only to build the address, which the stand-in does itself.
    const std::vector<uint8_t> address = MCDirectPlay::CreateCompoundAddress(elements);
    return static_cast<int32_t>(DirectPlay->InitializeConnection(address, 0));
}

bool MCSessionManager::FindModems()
{
    if (CurrentSession() != nullptr || ConnectModem("", "") != 0)
    {
        return false;
    }

    // Port: not reached. MCDirectPlay has no modem service provider, so ConnectModem always fails above. The original
    // went on to read the modem connection's address and walk it with the lobby's EnumAddress, collecting the names.
    _ModemNames.clear();
    return false;
}

std::optional<std::string> MCSessionManager::GetModemName(int32_t index) const
{
    if (index < 0 || static_cast<size_t>(index) >= _ModemNames.size())
    {
        return std::nullopt;
    }

    return _ModemNames[static_cast<size_t>(index)];
}

bool MCSessionManager::WasLaunchedFromLobby()
{
    return LobbyLaunchArgs.Active;
}

bool MCSessionManager::JoinsThroughThisComputer(std::string_view address)
{
    constexpr std::string_view launcherDefault = "127.0.0.1";
    const std::string_view host = address.substr(0, address.find(':'));
    const std::optional<uint32_t> ip = MCSocket::Resolve(host.empty() ? launcherDefault : host);
    return ip.has_value() && MCSocket::IsLoopback(*ip);
}

MCTelemetry::MCMatchRoute MCSessionManager::RouteToHost() const
{
    using MCTelemetry::MCMatchRoute;

    if (Internet != nullptr)
    {
        switch (Internet->HostPath())
        {
            case MCIceLink::Path::DirectIpv6:
            case MCIceLink::Path::DirectIpv4:
                return MCMatchRoute::Direct;
            case MCIceLink::Path::Relay:
            case MCIceLink::Path::Service:
                return MCMatchRoute::Relay;
            case MCIceLink::Path::None:
                return MCMatchRoute::Unknown;
        }
    }

    if (CurrentConnection != MCNetProtocol::TcpIp)
    {
        return CurrentConnection == MCNetProtocol::Ipx ? MCMatchRoute::Network : MCMatchRoute::Unknown;
    }

    // A numeric address only: a name would be asked for on the network, and is never a launcher's.
    const std::string_view host = std::string_view(_TcpAddress).substr(0, _TcpAddress.find(':'));
    const bool numeric = !host.empty() && host.find_first_not_of("0123456789.") == std::string_view::npos;
    return numeric && JoinsThroughThisComputer(host) ? MCMatchRoute::Launcher : MCMatchRoute::Network;
}

uint32_t MCSessionManager::SetupLobbyConnection(const std::function<void()>& showStatus,
                                                const std::function<void()>& hideStatus)
{
    if (!LobbyLaunchArgs.Active)
    {
        if (DirectPlay != nullptr)
        {
            DirectPlay->Close();
        }

        DirectPlay = std::make_unique<MCDirectPlay>();
        return DPERR_NOTLOBBIED;
    }

    if (DirectPlay != nullptr)
    {
        DirectPlay->Close();
    }

    DirectPlay = std::make_unique<MCDirectPlay>();

    std::string playerName = LaunchPlayerName();

    // A launcher's name is kept as the one entered (the original's); a start without one keeps what was entered.
    // Port-only (Redux HD): so does an offensive one, played under its stand-in.
    if (playerName == LobbyLaunchArgs.PlayerName)
    {
        SaveUserName(playerName);
    }

    if (LobbyLaunchArgs.IsHost)
    {
        std::string sessionName =
            !LobbyLaunchArgs.SessionName.empty() ? LobbyLaunchArgs.SessionName : (playerName + "'s game");

        // Port (Redux HD): an internet game's made on the service once the connection is chosen (choosing it again
        // would leave a session, and the game with it).
        ConnectTcp(LobbyLaunchArgs.Address);

        if (LobbyLaunchArgs.Internet)
        {
            if (const uint32_t started = StartLobbyInternetGame(); started != DP_OK)
            {
                return started;
            }

            // Port-only (Redux HD): back after a restart into an update, still MCO's (a guest hears it from the service).
            McoMatch = LobbyLaunchArgs.McoMatch;
        }

        // Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): MCO's launcher's game
        // hosting a session's battle hosts it on our games service too, for the room's Redux HD players; failing that,
        // as before, on this computer alone.
        else if (const std::optional<std::string> mco = MCMcoApi::LauncherSessionKey(sessionName))
        {
            if (const std::optional<uint16_t> port = PortIn(LobbyLaunchArgs.Address))
            {
                HostMcoBattleToo(*mco, *port);
            }
        }

        MCFidpSession session(_AppGuid);
        session.SetName(sessionName);
        session.SessionDesc.dwMaxPlayers = static_cast<uint32_t>(LobbyLaunchArgs.RoomPlayers());

        const int32_t result = HostSession(session, playerName);

        if (result != 0)
        {
            SDL_Log("SetupLobbyConnection: failed to host session (result %d)", result);
            EndInternet();
            return DPERR_CANTCREATESESSION;
        }

        ServerID = MyPlayerID;
        IsHost = true;
        SDL_Log("SetupLobbyConnection: hosting \"%s\" as \"%s\"", sessionName.c_str(), playerName.c_str());
        return DP_OK;
    }
    else
    {
        // Port (Redux HD): an internet game's code is its address, as the service and its links name it.
        std::string targetAddr = !LobbyLaunchArgs.Address.empty() ? LobbyLaunchArgs.Address : "127.0.0.1";

        if (LobbyLaunchArgs.Internet)
        {
            targetAddr = MCInternetGame::CodeOf(targetAddr);
        }

        ConnectTcp(targetAddr);

        // Port-only (Redux HD): a launcher's game joined at this computer's own address reaches its host through the
        // launcher's relay here (MechCommander Online's), which the session's other machines can't reach it through: it
        // never takes the session over, so its host's leaving ends the session at once, as before the rollover.
        if (!LobbyLaunchArgs.Internet && DirectPlay != nullptr && JoinsThroughThisComputer(targetAddr))
        {
            SDL_Log("SetupLobbyConnection: joining through this computer (%s): this game never takes the session over",
                    targetAddr.c_str());
            DirectPlay->NeverTakeOver();
        }

        if (showStatus)
        {
            showStatus();
        }

        // A press from before the wait doesn't cancel it.
        MCInput::GetAsyncKeyState(VK_ESCAPE);

        // Port (Redux HD): an internet game's link to its host opens before the search.
        if (LobbyLaunchArgs.Internet)
        {
            if (const uint32_t started = StartLobbyInternetGame(); started != DP_OK)
            {
                if (hideStatus)
                {
                    hideStatus();
                }

                return started;
            }
        }

        SDL_Log("SetupLobbyConnection: connecting to %s as \"%s\"...", targetAddr.c_str(), playerName.c_str());

        // Port-only (Redux HD; the workspace's SPEC-launcher-route.md): MCO's launcher's match over our links, when the
        // player's NETWORK ROUTE and its host let it.
        bool asksOurs = GFastestRoute != 0 && !LobbyLaunchArgs.Internet && JoinsThroughThisComputer(targetAddr);

        for (int32_t attempt = 0; attempt < LobbyJoinTries; ++attempt)
        {
            const MCOurRoute ours = asksOurs ? TryOurRoute(targetAddr, playerName) : MCOurRoute::None;
            asksOurs = ours == MCOurRoute::NoRoomYet;

            if (ours == MCOurRoute::Joined || ours == MCOurRoute::CalledOff)
            {
                if (hideStatus)
                {
                    hideStatus();
                }

                return ours == MCOurRoute::Joined ? DP_OK : DPERR_USERCANCEL;
            }

            // Not found for our links yet, it isn't joined over the launcher's relay either: its answer may come between.
            MCLobbyJoin tried = asksOurs ? MCLobbyJoin::NoRoom : TryLobbyJoin(playerName);

            // Port-only (the personal build): a rejoin finding its room there but full or started (the list of rooms
            // to join leaves those out) stops at once, saying so.
            if (tried == MCLobbyJoin::NoRoom && LobbyLaunchArgs.Rejoin)
            {
                if (const MCRoomRefusal refusal = LobbyRoomRefusal(); refusal != MCRoomRefusal::Gone)
                {
                    SDL_Log("SetupLobbyConnection: the room at %s takes no one now", targetAddr.c_str());
                    LastRoomRefusal = refusal;
                    tried = MCLobbyJoin::Refused;
                }
            }

            if (tried != MCLobbyJoin::NoRoom)
            {
                if (hideStatus)
                {
                    hideStatus();
                }

                // A session that refuses the join (full, or gone) is not tried again.
                if (tried != MCLobbyJoin::Joined)
                {
                    EndInternet();
                    return DPERR_NOSESSIONS;
                }

                return DP_OK;
            }

            // The window stays responsive while it waits, and Escape (or closing it) gives up.
            if (!KeepWaiting(LobbyJoinEveryMs))
            {
                if (hideStatus)
                {
                    hideStatus();
                }

                EndInternet();
                return DPERR_USERCANCEL;
            }
        }

        if (hideStatus)
        {
            hideStatus();
        }

        SDL_Log("SetupLobbyConnection: timed out connecting to %s", targetAddr.c_str());
        LastRoomRefusal = LobbyRoomRefusal();
        EndInternet();
        return DPERR_NOSESSIONS;
    }
}

bool MCSessionManager::BeginInternet(bool host, std::string_view code, bool isPublic,
                                     std::optional<MCInternetPlace> place, std::string_view mcoSession,
                                     uint16_t mcoPort)
{
    const MCOptionalRef<MCNetSwitch> net = MCNetSwitch::Of(MCGameContext::Current().Net());

    if (!net || !MCInternetGame::Available())
    {
        SDL_Log("MCSessionManager: this game has no internet games");
        return false;
    }

    EndInternet();
    // Port-only (Redux HD): one internet game on the network at a time: a goodbye riding one ends first.
    EndInternetGoodbye();
    Internet = !host   ? MCInternetGame::Join(net->get(), code, isPublic)
               : place ? MCInternetGame::HostAgain(net->get(), isPublic, *place)
                       : MCInternetGame::Host(net->get(), isPublic, mcoSession, mcoPort);

    // Port-only (Redux HD): a session rolling over reaches its new host once the service says the game is its.
    if (Internet != nullptr && DirectPlay != nullptr)
    {
        DirectPlay->SetRolloverReach([this] { return Internet != nullptr && Internet->HostReached(); },
                                     InternetRolloverWait, InternetReturnWait);
        DirectPlay->SetHostService(
            {.Words = [this] { return Internet != nullptr ? Internet->HostWords() : std::nullopt; },
             .Loading =
                 []
             {
                 const std::shared_ptr<MCMultiPlayer> match = MultiPlayer();
                 return match != nullptr && match->PrepareScenarioReceived && !match->InMission;
             },
             .AskFor =
                 []
             {
                 const std::shared_ptr<MCMultiPlayer> match = MultiPlayer();
                 return match != nullptr && match->InMission ? InternetBattleAskFor : InternetRolloverWait;
             },
             .Ask =
                 [this]
             {
                 if (Internet != nullptr)
                 {
                     Internet->AskToTakeOver();
                 }
             },
             .Answer = [this] { return Internet != nullptr ? Internet->TakeoverAnswer() : MCHostAnswer::Never; }});
    }

    return Internet != nullptr;
}

uint32_t MCSessionManager::StartLobbyInternetGame()
{
    // The code alone: a port after it is DirectPlay's (the game's port on its host), not the service's.
    const std::string_view address = LobbyLaunchArgs.Address;

    LastKeptOut.reset();

    if (!BeginInternet(LobbyLaunchArgs.IsHost, address.substr(0, address.find(':')), LobbyLaunchArgs.Public,
                       LobbyLaunchArgs.Place))
    {
        LastRoomRefusal = MCRoomRefusal::Gone;
        return LobbyLaunchArgs.IsHost ? DPERR_CANTCREATESESSION : DPERR_NOSESSIONS;
    }

    for (;;)
    {
        const MCInternetGame::Stage stage = Internet->Update();

        if (stage == MCInternetGame::Stage::Ready)
        {
            return DP_OK;
        }

        if (stage == MCInternetGame::Stage::Failed)
        {
            LastRoomRefusal = MCRoomRefusalOf(Internet->Refusal());
            LastKeptOut = Internet->KeptOut();
            EndInternet();
            return LobbyLaunchArgs.IsHost ? DPERR_CANTCREATESESSION : DPERR_NOSESSIONS;
        }

        if (!KeepWaiting(LobbyInternetEveryMs))
        {
            EndInternet();
            return DPERR_USERCANCEL;
        }
    }
}

bool MCSessionManager::HostMcoBattleToo(std::string_view mcoSession, uint16_t port)
{
    // The port MCO's launcher gave this game, at which the battle's Redux HD guests join it over our links too.
    if (!BeginInternet(true, {}, true, std::nullopt, mcoSession, port))
    {
        SDL_Log("SetupLobbyConnection: MechCommander Online's battle hosted on this computer alone: no internet games");
        return false;
    }

    const auto until = std::chrono::steady_clock::now() + McoServiceWait;

    for (MCInternetGame::Stage stage = Internet->Update(); stage != MCInternetGame::Stage::Ready;
         stage = Internet->Update())
    {
        if (stage == MCInternetGame::Stage::Failed || std::chrono::steady_clock::now() >= until ||
            !KeepWaiting(LobbyInternetEveryMs))
        {
            SDL_Log("SetupLobbyConnection: our games service didn't take MechCommander Online's battle; hosted on this "
                    "computer alone");
            EndInternet();
            return false;
        }
    }

    auto loopback = MCMcoBridge::MCLoopback::Start(
        port, Internet->Carrier(MCMcoBridge::MCLoopback::StreamsMost), [](std::string_view note)
        { SDL_Log("MechCommander Online's loopback: %.*s", static_cast<int>(note.size()), note.data()); });

    if (!loopback)
    {
        SDL_Log("SetupLobbyConnection: MechCommander Online's battle hosted on this computer alone: %s",
                loopback.error().c_str());
        EndInternet();
        return false;
    }

    McoLoopback = std::move(*loopback);
    SDL_Log("SetupLobbyConnection: MechCommander Online's battle hosted on our games service too, as game %s",
            HostedInternetCode().value_or("?").c_str());
    return true;
}

MCSessionManager::MCOurRoute MCSessionManager::TryOurRoute(std::string_view launcherAddress,
                                                           std::string_view playerName)
{
    const std::optional<uint16_t> helperPort = PortIn(launcherAddress);

    if (!helperPort || !MCInternetGame::Available())
    {
        return MCOurRoute::None;
    }

    const auto sessions = GetSessions();

    if (!sessions.has_value() || sessions->empty())
    {
        return MCOurRoute::NoRoomYet;
    }

    // The match by the name MCO's launcher gives its host's session, and a host that takes the sign-in the guest's
    // launcher waits for: any other is joined over MCO's relay alone.
    const std::shared_ptr<MCFidpSession> listed = sessions->front();
    const std::optional<std::string> match = MCMcoApi::LauncherSessionKey(listed->Name);

    if (!match || !DirectPlay->TakesSignIns(listed->SessionDesc.guidInstance))
    {
        SDL_Log("SetupLobbyConnection: the host's game takes no sign-in: joined over MechCommander Online's relay");
        return MCOurRoute::None;
    }

    bool calledOff = false;
    const std::optional<MCServiceMcoGame> game = MCInternetGame::McoGame(*match, LauncherMatchWait,
                                                                         [&]
                                                                         {
                                                                             calledOff = calledOff || !KeepWaiting(0);
                                                                             return calledOff;
                                                                         });

    if (calledOff)
    {
        return MCOurRoute::CalledOff;
    }

    if (!game)
    {
        SDL_Log("SetupLobbyConnection: the match isn't on our games service: joined over MechCommander Online's relay");
        return MCOurRoute::None;
    }

    const DPSESSIONDESC2 session = listed->SessionDesc;
    const MCOurRoute joined = JoinOverOurs(*game, *helperPort, session.guidInstance, playerName);

    if (joined != MCOurRoute::Joined)
    {
        // As it was: the launcher's address, where this game never takes the session over.
        EndInternet();
        ConnectTcp(launcherAddress);
        DirectPlay->NeverTakeOver();
        SDL_Log("SetupLobbyConnection: the match wasn't joined over our links: %s",
                joined == MCOurRoute::CalledOff ? "called off" : "joined over MechCommander Online's relay");
        return joined;
    }

    return SignInToLauncher(*helperPort, session) ? MCOurRoute::Joined : MCOurRoute::CalledOff;
}

MCSessionManager::MCOurRoute MCSessionManager::TimeRoutes(const MCServiceMcoGame& ours, uint16_t helperPort)
{
    MCNetTransport& links = MCGameContext::Current().Net();
    const std::optional<uint32_t> host = links.Resolve(ours.Code);

    if (!host)
    {
        return MCOurRoute::None;
    }

    // MCO's helper is on this computer, not on our links; its answers go to whoever asked last, which is this alone now.
    MCSocketTransport system;
    MCSearchTimer overMco(system, MCSocket::Address{MCSocket::LoopbackIp, helperPort}, _AppGuid);
    MCSearchTimer overOurs(links, MCSocket::Address{*host, ours.Port != 0 ? ours.Port : MCDirectPlay::DefaultPort},
                           _AppGuid);
    const auto until = std::chrono::steady_clock::now() + RouteTimingWait;
    bool timed = false;

    while (!timed && std::chrono::steady_clock::now() < until)
    {
        const bool mcoTimed = overMco.Update();
        const bool oursTimed = overOurs.Update();
        timed = mcoTimed && oursTimed;

        if (!KeepWaiting(RouteTimingEveryMs))
        {
            return MCOurRoute::CalledOff;
        }
    }

    const std::optional<double> mcoMs = overMco.Middle();
    const std::optional<double> oursMs = overOurs.Middle();
    const auto said = [](const std::optional<double>& ms)
    { return ms.has_value() ? std::format("{:.0f} ms", *ms) : std::string("no answer in time"); };
    const bool sooner = oursMs.has_value() && mcoMs.has_value() && *oursMs + RouteGainMs <= *mcoMs;
    SDL_Log("SetupLobbyConnection: the host's answer over our links: %s; over MechCommander Online's relay: %s: played "
            "over %s",
            said(oursMs).c_str(), said(mcoMs).c_str(), sooner ? "ours" : "MechCommander Online's");
    return sooner ? MCOurRoute::Joined : MCOurRoute::None;
}

MCSessionManager::MCOurRoute MCSessionManager::JoinOverOurs(const MCServiceMcoGame& game, uint16_t helperPort,
                                                            const _GUID& session, std::string_view playerName)
{
    // At the port MCO's launcher gave the host's game (the service says it), else the game's own.
    ConnectTcp(game.Port != 0 ? std::format("{}:{}", game.Code, game.Port) : game.Code);
    // The match ends with its host, as over MCO's relay: MCO's launcher closes this game as the host's goes.
    DirectPlay->NeverTakeOver();

    // Its links take relays only: a launcher's room's players are strangers.
    if (!BeginInternet(false, game.Code, true))
    {
        return MCOurRoute::None;
    }

    const auto until = std::chrono::steady_clock::now() + LauncherLinkWait;
    bool sooner = false;

    while (std::chrono::steady_clock::now() < until)
    {
        const MCInternetGame::Stage stage = Internet->Update();

        // The host timed over both ways, before either is joined: MCO's helper takes one connection.
        if (stage == MCInternetGame::Stage::Ready && !sooner)
        {
            if (const MCOurRoute timed = TimeRoutes(game, helperPort); timed != MCOurRoute::Joined)
            {
                return timed;
            }

            sooner = true;
        }

        if (stage == MCInternetGame::Stage::Failed)
        {
            return MCOurRoute::None;
        }

        if (stage == MCInternetGame::Stage::Ready)
        {
            // The match's own session alone, as MCO's relay lists it.
            const auto sessions = GetSessions();
            const bool found = sessions.has_value() && FindMatchingSession(session) != nullptr;

            if (found)
            {
                const int32_t result = JoinSession(session, playerName);

                if (result != 0)
                {
                    SDL_Log("SetupLobbyConnection: the match refused this game over our links (result %d)", result);
                    return MCOurRoute::None;
                }

                IsHost = false;
                // MCO's room's battle, never one of ours to seat there (network/MCMcoSeats).
                McoMatch = true;
                SDL_Log("SetupLobbyConnection: joined session \"%s\" over our links, as game %s",
                        CurrentSession()->Name.c_str(), game.Code.c_str());
                return MCOurRoute::Joined;
            }
        }

        if (!KeepWaiting(LobbyInternetEveryMs))
        {
            return MCOurRoute::CalledOff;
        }
    }

    return MCOurRoute::None;
}

bool MCSessionManager::SignInToLauncher(uint16_t helperPort, const DPSESSIONDESC2& session)
{
    LauncherSignIn = std::make_unique<MCLauncherSignIn>(helperPort, session);
    MCLauncherSignIn::Stage stage = LauncherSignIn->Update();

    // The session's own messages wait in DirectPlay meanwhile. The player's Escape says nothing here, the room joined;
    // the window's closing does.
    while (stage != MCLauncherSignIn::Stage::In && stage != MCLauncherSignIn::Stage::Failed)
    {
        if (!MCInput::WaitMessage(LobbyInternetEveryMs))
        {
            EndInternet();
            return false;
        }

        static_cast<void>(Internet->Update());
        stage = LauncherSignIn->Update();
    }

    if (stage == MCLauncherSignIn::Stage::In)
    {
        SDL_Log("SetupLobbyConnection: signed in to the match over MechCommander Online's relay");
        return true;
    }

    // Nothing to fall back to: MCO's helper takes one connection. Its launcher may end this game.
    SDL_Log("SetupLobbyConnection: signing in to the match over MechCommander Online's relay failed: %s",
            LauncherSignIn->Why().c_str());
    return true;
}

void MCSessionManager::SearchAtHostPort()
{
    if (const uint16_t port = Internet != nullptr ? Internet->HostPort() : uint16_t{0}; port != 0)
    {
        DirectPlay->SearchAt(port);
        McoMatch = true;
    }
}

bool MCSessionManager::HostsMcoBattle() const
{
    return McoLoopback != nullptr && Internet != nullptr && IsHost;
}

void MCSessionManager::EndInternet(std::chrono::milliseconds wait)
{
    // Port-only (Redux HD): an MCO battle's port on this computer goes with the internet game it led into.
    McoLoopback.reset();
    // A launcher's guest's sign-in goes last, whichever way this ends: MCO's launcher closes the game as it does, and the
    // match's host hears this game leave first.
    const std::unique_ptr<MCLauncherSignIn> signIn = std::move(LauncherSignIn);

    if (Internet == nullptr)
    {
        return;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md): the game's MCO room (a host's) or seat (a guest's) goes with it.
    MCMcoSeats::Ended();
    // Port-only (Redux HD): a join under way over the game's links goes with them.
    CallOffJoin();

    // DirectPlay lets go of its sockets first: they're on the game's links. (Port-only, Redux HD: a host's session rolls
    // over to another machine, unless its game restarts into an update, its place kept: its guests wait for it.)
    if (DirectPlay != nullptr)
    {
        if (Internet->KeepsPlace() || !HandsOn)
        {
            DirectPlay->Close();
        }
        else
        {
            DirectPlay->Leave();
        }
    }

    Internet->End(wait);
    Internet.reset();
}

std::optional<std::string> MCSessionManager::HostedInternetCode() const
{
    return Internet != nullptr && Internet->Hosting() && !Internet->Code().empty() ? std::optional(Internet->Code())
                                                                                   : std::nullopt;
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): this machine's player's name <paramref name="playerName"/> as it goes to a match: never an
    /// offensive one, wherever it came from.
    /// </summary>
    DPNAME OwnName(std::string_view playerName)
    {
        return {MCNameFilter::PlayerName(playerName), std::nullopt};
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): the host's session says its co-op room
    /// <paramref name="coop"/> (none: a match's, as before co-op) in the words LAN's search lists it by, its description
    /// sent again as they change (CHANGE, NEXT MISSION).
    /// </summary>
    void SayCoopOnLan(MCFidpSession& session, MCDirectPlay& directPlay,
                      const std::optional<MCCoopListings::MCHosted>& coop)
    {
        const MCCoopListings::MCLanWords words = MCCoopListings::LanWords(coop);
        DPSESSIONDESC2& desc = session.SessionDesc;

        if (desc.dwUser1 == words.Mark && desc.dwUser2 == words.Facts)
        {
            return;
        }

        desc.dwUser1 = words.Mark;
        desc.dwUser2 = words.Facts;

        if (const uint32_t result = directPlay.SetSessionDesc(desc, 0); result != DP_OK)
        {
            SDL_Log(
                "MCSessionManager: game \"%s\"'s co-op words (0x%08x) couldn't go in its session (DirectPlay's 0x%08x)",
                session.Name.c_str(), words.Facts, result);
        }
    }
}

void MCSessionManager::TendInternet()
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a host's co-op room, as LAN and INTERNET list it.
    const std::shared_ptr<MCFidpSession> hosted = IsHost ? CurrentSession() : nullptr;
    const std::optional<MCCoopListings::MCHosted> coop =
        hosted != nullptr ? MCCoopListings::Hosted() : std::optional<MCCoopListings::MCHosted>();

    if (hosted != nullptr && DirectPlay != nullptr)
    {
        SayCoopOnLan(*hosted, *DirectPlay, coop);
    }

    if (Internet == nullptr)
    {
        return;
    }

    // A game whose service socket ended (the service refused it, or it can't come back) plays on over its links: only
    // its place on the service is gone (Update says why in the log).
    Internet->Update();
    const std::shared_ptr<MCFidpSession> session = CurrentSession();
    const bool inRoom = GlobalLog() != nullptr && GlobalLog()->Room.Made();

    // (A guest's too: the battle may be left to it.)
    if (inRoom)
    {
        _ListedMission = GlobalLog()->Room.MissionName;
    }

    if (!IsHost || session == nullptr)
    {
        return;
    }

    if (const MCOptionalRef<MCLogChat> chat = MenusChat(); Internet->TakeUnlistedNotice() && chat.has_value())
    {
        chat->get().AddLine(std::format(UnlistedFormat, MCServiceListedPerNetwork));
    }

    // The room as the service's list shows it, with the mission the host picked on its room's screen. Port-only (Redux
    // HD): in battle, once its room's screens are gone (MCMission::StartScenario), the mission it last showed.
    // Port fix (Redux HD): in battle too when its first host locked it (LockSession), the session since left to this
    // machine: it was listed as an open room, which nobody who picked it could join.
    MCServiceRoom room{.Name = session->Name,
                       .Max = static_cast<int32_t>(session->SessionDesc.dwMaxPlayers),
                       .Battle = Started(*session)};

    if (inRoom || room.Battle)
    {
        room.Mission = _ListedMission;
    }

    for (const std::shared_ptr<MCFidpPlayer>& player : Players)
    {
        room.Players.push_back(player->Name);
    }

    if (coop.has_value())
    {
        room.Coop = coop->Listing;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md): its MCO room's id, MCO's waiting players counted.
    MCMcoSeats::FillRoom(room);
    Internet->SetRoom(std::move(room));
}

MCLobbyJoin MCSessionManager::TryLobbyJoin(std::string_view playerName, bool waitForHost)
{
    int32_t joinResult = JoinUnderWay;

    // Port-only (Redux HD): a join under way (a try that didn't wait for the host) moved along.
    if (!waitForHost && Joining())
    {
        joinResult = TendJoin();
    }
    else
    {
        // Port-only (Redux HD): a try over the menus searches without waiting for answers too (60 ms of the game's
        // thread a try): what answered the last try's search is listed by this one.
        const auto sessions = GetSessions(waitForHost);

        if (!sessions.has_value() || sessions->empty())
        {
            return MCLobbyJoin::NoRoom;
        }

        std::shared_ptr<MCFidpSession> targetSession;

        if (!LobbyLaunchArgs.SessionName.empty())
        {
            const auto named = std::ranges::find_if(*sessions, [](const std::shared_ptr<MCFidpSession>& session)
                                                    { return session->Name == LobbyLaunchArgs.SessionName; });
            targetSession = named != sessions->end() ? *named : nullptr;
        }
        else
        {
            targetSession = sessions->front();
        }

        if (targetSession == nullptr)
        {
            return MCLobbyJoin::NoRoom;
        }

        joinResult = waitForHost ? JoinSession(targetSession->SessionDesc.guidInstance, playerName)
                                 : BeginJoin(targetSession->SessionDesc.guidInstance, playerName);
    }

    if (joinResult == JoinUnderWay)
    {
        return MCLobbyJoin::Joining;
    }

    if (joinResult != 0)
    {
        SDL_Log("SetupLobbyConnection: could not join the room (result %d)", joinResult);
        LastRoomRefusal = !RefusalReason().empty() ? MCRoomRefusal::Lacks : LobbyRoomRefusal(waitForHost);
        return MCLobbyJoin::Refused;
    }

    IsHost = false;
    SDL_Log("SetupLobbyConnection: joined session \"%s\"", CurrentSession()->Name.c_str());
    return MCLobbyJoin::Joined;
}

std::string MCSessionManager::RefusalReason() const
{
    return _Refusal;
}

MCRoomRefusal MCSessionManager::LobbyRoomRefusal(bool waitForAnswers)
{
    if (DirectPlay == nullptr)
    {
        return MCRoomRefusal::Gone;
    }

    SearchAtHostPort();
    // Every session there, whatever its state: the available ones alone are what GetSessions lists.
    std::optional<DPSESSIONDESC2> room;
    DPSESSIONDESC2 desc{};
    desc.dwSize = sizeof(DPSESSIONDESC2);
    desc.guidApplication = _AppGuid;
    const uint32_t every = EnumSessionFlags & ~DPENUMSESSIONS_AVAILABLE;
    DirectPlay->EnumSessions(
        desc, 0,
        [&](const DPSESSIONDESC2& session, uint32_t flags)
        {
            if ((flags & DPESC_TIMEDOUT) != 0)
            {
                return false;
            }

            if (LobbyLaunchArgs.SessionName.empty() ||
                MCFidpSession::CheckedName(session.SessionName.value_or(std::string())) == LobbyLaunchArgs.SessionName)
            {
                room = session;
                return false;
            }

            return true;
        },
        waitForAnswers ? every : every | MCENUMSESSIONS_NOWAIT);

    if (!room.has_value())
    {
        return MCRoomRefusal::Gone;
    }

    if ((room->dwFlags & (DPSESSION_NEWPLAYERSDISABLED | DPSESSION_JOINDISABLED)) != 0)
    {
        return MCRoomRefusal::Started;
    }

    return room->dwCurrentPlayers >= room->dwMaxPlayers ? MCRoomRefusal::Full : MCRoomRefusal::Gone;
}

void MCSessionManager::AdmitNewPlayers(bool admit)
{
    const std::shared_ptr<MCFidpSession> session = CurrentSession();

    if (session == nullptr || !IsHost || DirectPlay == nullptr)
    {
        return;
    }

    // The game's own lock (_SessionLocked: how its messages go out once the room is closed) stays as it is.
    if (admit)
    {
        session->SessionDesc.dwFlags &= ~DPSESSION_NEWPLAYERSDISABLED;
    }
    else
    {
        session->SessionDesc.dwFlags |= DPSESSION_NEWPLAYERSDISABLED;
    }

    DirectPlay->SetSessionDesc(session->SessionDesc, 0);
}

int32_t MCSessionManager::PlayersIn() const
{
    int32_t in = 0;

    if (DirectPlay != nullptr)
    {
        // (None in, with no session open.)
        DirectPlay->EnumPlayers(
            [&in](uint32_t, uint32_t, const DPNAME&, uint32_t)
            {
                in++;
                return true;
            },
            0);
    }

    return in;
}

bool MCSessionManager::LimitPlayers(int32_t most)
{
    const std::shared_ptr<MCFidpSession> session = CurrentSession();

    if (session == nullptr || !IsHost || DirectPlay == nullptr)
    {
        return false;
    }

    if (const int32_t in = PlayersIn(); in > most)
    {
        SDL_Log("MCSessionManager: \"%s\" isn't limited to %d players: %d are in", session->Name.c_str(), most, in);
        return false;
    }

    DPSESSIONDESC2 limited = session->SessionDesc;
    limited.dwMaxPlayers = static_cast<uint32_t>(most);

    if (const uint32_t result = DirectPlay->SetSessionDesc(limited, 0); result != DP_OK)
    {
        SDL_Log("MCSessionManager: \"%s\" couldn't be limited to %d players (0x%08x)", session->Name.c_str(), most,
                result);
        return false;
    }

    session->SessionDesc = limited;
    SDL_Log("MCSessionManager: \"%s\" takes at most %d players", session->Name.c_str(), most);
    return true;
}

int32_t MCSessionManager::Dial()
{
    if (CurrentConnection != MCNetProtocol::Modem)
    {
        return 1;
    }

    ClearSessionList();
    DPSESSIONDESC2 desc{};
    desc.dwSize = sizeof(DPSESSIONDESC2);
    desc.guidApplication = _AppGuid;
    return static_cast<int32_t>(DirectPlay->EnumSessions(desc, 0, SessionAdder(), EnumSessionFlags));
}

void MCSessionManager::CancelDialing()
{
    DestroyDirectPlayInterface();
    CreateDirectPlayInterface();
}

bool MCSessionManager::IsTcpAvailable()
{
    // Port: the original looked for the TCP/IP stack in the registry. The port's transport is TCP/IP: available when
    // the sockets library starts.
    if (!_TcpChecked)
    {
        _TcpAvailable = MCSocket::Startup();
        _TcpChecked = true;
    }

    return _TcpAvailable;
}

bool MCSessionManager::IsIpxAvailable()
{
    // Port: the original looked for the IPX stack in the registry. The port's "IPX" connection is its LAN search over
    // TCP/IP (see MCDirectPlay), available with TCP/IP.
    if (!_IpxChecked)
    {
        _IpxAvailable = MCSocket::Startup();
        _IpxChecked = true;
    }

    return _IpxAvailable;
}

bool MCSessionManager::IsModemAvailable()
{
    // Original behaviour: the "checked" flag is never set, so every call looks for modems again.
    return FindModems() && GetModemName(0).has_value();
}

// ---- sessions ------------------------------------------------------------------------------------------------------

void MCSessionManager::AddSession(const DPSESSIONDESC2& desc)
{
    if (const std::shared_ptr<MCFidpSession> current = CurrentSession();
        current != nullptr && MCSameGuid(current->SessionDesc.guidInstance, desc.guidInstance))
    {
        return;
    }

    Sessions.push_back(std::make_shared<MCFidpSession>(desc));
}

MCEnumSessionsCallback MCSessionManager::SessionAdder()
{
    return [this](const DPSESSIONDESC2& session, uint32_t flags)
    {
        if ((flags & DPESC_TIMEDOUT) != 0)
        {
            return false;
        }

        AddSession(session);
        return true;
    };
}

void MCSessionManager::ClearSessionList()
{
    const std::shared_ptr<MCFidpSession> current = CurrentSession();
    std::erase_if(Sessions, [&](const auto& session) { return session != current; });
}

std::optional<std::vector<std::shared_ptr<MCFidpSession>>> MCSessionManager::GetSessions(bool waitForAnswers)
{
    if (DirectPlay == nullptr)
    {
        return std::nullopt;
    }

    ClearSessionList();
    SearchAtHostPort();
    DPSESSIONDESC2 desc{};
    desc.dwSize = sizeof(DPSESSIONDESC2);
    desc.guidApplication = _AppGuid;
    DirectPlay->EnumSessions(desc, 0, SessionAdder(),
                             waitForAnswers ? EnumSessionFlags : EnumSessionFlags | MCENUMSESSIONS_NOWAIT);
    return Sessions;
}

std::shared_ptr<MCFidpSession> MCSessionManager::FindMatchingSession(const _GUID& sessionGUID)
{
    const auto found = std::ranges::find_if(Sessions, [&](const auto& session)
                                            { return MCSameGuid(session->SessionDesc.guidInstance, sessionGUID); });
    return found != Sessions.end() ? *found : nullptr;
}

int32_t MCSessionManager::HostSession(const MCFidpSession& session, std::string_view playerName)
{
    Assert(DirectPlay != nullptr, 0, "Can't host session.  No DirectPlayObject");
    // Port-only (Redux HD): the last room's goodbye ends first: it holds the port, which this session may take.
    EndGoodbye();
    // Port-only (Redux HD): a room hosted again for a rematch (MCRoomEnd) is listed out of battle, as its guests can
    // join it: the last match's start was that session's, and its mission too.
    GameStarted = false;
    _ListedMission.clear();

    if (DirectPlay->Open(session.SessionDesc, DPOPEN_CREATE | DPOPEN_RETURNSTATUS) != DP_OK)
    {
        return -1;
    }

    // Port fix (Redux HD): a host only once there's a session to host. One whose port was taken stayed a host in name,
    // and joined the next room as if it were its own: numbered 0, deaf to the room's host.
    IsHost = true;
    // Port: the game's say on each player who joins, at the door, and (Port-only, Redux HD) the name it's told.
    DirectPlay->SetAdmission(Admission);
    DirectPlay->SetJoinName(JoinName);

    // Port-only (Redux HD; the workspace's SPEC-launcher-route.md): MCO's launcher's battle, hosted on our games service
    // too, takes its guests' sign-ins, which come in through MCO's helper here (GuestAt's empty name), never over a link.
    if (McoLoopback != nullptr)
    {
        DirectPlay->SetSignIns(
            [this](uint32_t ip)
            {
                const std::optional<std::string> guest =
                    Internet != nullptr ? Internet->GuestAt(ip) : std::optional<std::string>();
                return guest.has_value() && guest->empty();
            });
    }

    _CurrentSession = Sessions.emplace_back(std::make_shared<MCFidpSession>(session));

    if (CreatePlayer(playerName) != 0)
    {
        IsHost = false;
        return -2;
    }

    SendSystemInformation();
    return 0;
}

int32_t MCSessionManager::JoinSession(const _GUID& sessionGUID, std::string_view playerName)
{
    // Port-only (Redux HD): the menus' join (BeginJoin) waited through: a lobby's start, which shows its wait.
    int32_t result = BeginJoin(sessionGUID, playerName);

    while (result == JoinUnderWay)
    {
        SDL_Delay(JoinWaitStepMs);
        result = TendJoin();
    }

    return result;
}

int32_t MCSessionManager::BeginJoin(const _GUID& sessionGUID, std::string_view playerName)
{
    Assert(DirectPlay != nullptr, 0);
    CallOffJoin();
    // An earlier join's refusal says nothing of this one, nor an earlier match's start or mission (should the room roll
    // over to this machine, its listing says whether this one's battle started).
    _Refusal.clear();
    GameStarted = false;
    _ListedMission.clear();
    const std::shared_ptr<MCFidpSession> session = FindMatchingSession(sessionGUID);

    if (session == nullptr)
    {
        return -1;
    }

    // Port-only (Redux HD): the game's say at the door too, should the session roll over to this machine.
    DirectPlay->SetAdmission(Admission);
    DirectPlay->SetJoinName(JoinName);
    _Join = MCJoining{.Session = session, .PlayerName = std::string(playerName)};
    return TendJoin();
}

int32_t MCSessionManager::TendJoin()
{
    if (!_Join.has_value())
    {
        return -1;
    }

    if (DirectPlay == nullptr)
    {
        SDL_Log("MCSessionManager: joining \"%s\" ended: no DirectPlay", _Join->Session->Name.c_str());
        _Join.reset();
        return -1;
    }

    MCJoining& join = *_Join;
    uint32_t playerID = 0;
    uint32_t result = DP_OK;

    if (join.Opened)
    {
        result = DirectPlay->CreatedPlayer(playerID);
    }
    else
    {
        result = DirectPlay->Open(join.Session->SessionDesc, DPOPEN_JOIN | DPOPEN_RETURNSTATUS | MCOPEN_NOWAIT);

        if (result == DP_OK)
        {
            // In the session: this machine's player asked for, as CreatePlayer makes it.
            join.Opened = true;
            _SessionLocked = false;
            _NewPlayerNumbers.fill(0);
            result = DirectPlay->BeginCreatePlayer(playerID, OwnName(join.PlayerName), PlayerData, 0);
        }
    }

    return result == DPERR_CONNECTING ? JoinUnderWay : EndJoin(result, playerID);
}

int32_t MCSessionManager::EndJoin(uint32_t result, uint32_t playerID)
{
    const MCJoining join = std::move(*_Join);
    _Join.reset();

    if (result == DP_OK)
    {
        // The session this machine's now (one search meanwhile may have listed it again, as another's).
        const _GUID& instance = join.Session->SessionDesc.guidInstance;
        std::erase_if(Sessions, [&](const std::shared_ptr<MCFidpSession>& listed)
                      { return listed != join.Session && MCSameGuid(listed->SessionDesc.guidInstance, instance); });

        if (std::ranges::find(Sessions, join.Session) == Sessions.end())
        {
            Sessions.push_back(join.Session);
        }

        _CurrentSession = join.Session;
        MyPlayerID = playerID;
        PlayerCreated();
        SendSystemInformation();
        return 0;
    }

    SDL_Log("MCSessionManager: joining \"%s\" as \"%s\" failed (%#x)", join.Session->Name.c_str(),
            join.PlayerName.c_str(), result);

    if (join.Opened)
    {
        // Port: refused at the door (or the room filled meanwhile): out of the session, free to join another, the
        // host's reason kept.
        _Refusal = DirectPlay->LastRefusal();
        SDL_Log("MCSessionManager: the room refused this player (%s)", _Refusal.c_str());
        DirectPlay->Close();
    }

    return static_cast<int32_t>(result);
}

void MCSessionManager::CallOffJoin()
{
    if (!_Join.has_value())
    {
        return;
    }

    SDL_Log("MCSessionManager: joining \"%s\" called off", _Join->Session->Name.c_str());
    _Join.reset();

    if (DirectPlay != nullptr)
    {
        DirectPlay->Close();
    }
}

bool MCSessionManager::LockSession()
{
    const std::shared_ptr<MCFidpSession> session = CurrentSession();

    if (session == nullptr || !IsHost)
    {
        return false;
    }

    session->SessionDesc.dwFlags |= DPSESSION_NEWPLAYERSDISABLED;
    const uint32_t result = DirectPlay->SetSessionDesc(session->SessionDesc, 0);
    _SessionLocked = true;
    GameStarted = true;

    if (result != DP_OK)
    {
        SDL_Log("MCSessionManager: \"%s\" couldn't be closed to new players (0x%08x)", session->Name.c_str(), result);
    }

    return result == DP_OK;
}

bool MCSessionManager::ReopenSession()
{
    const std::shared_ptr<MCFidpSession> session = CurrentSession();

    if (session == nullptr || !IsHost || DirectPlay == nullptr)
    {
        return false;
    }

    session->SessionDesc.dwFlags &= ~DPSESSION_NEWPLAYERSDISABLED;
    const uint32_t result = DirectPlay->SetSessionDesc(session->SessionDesc, 0);
    _SessionLocked = false;
    GameStarted = false;

    if (result != DP_OK)
    {
        SDL_Log("MCSessionManager: \"%s\" couldn't be opened to new players again (0x%08x)", session->Name.c_str(),
                result);
        return false;
    }

    SDL_Log("MCSessionManager: \"%s\" takes new players again", session->Name.c_str());
    return true;
}

MCHostLink MCSessionManager::HostLink() const
{
    return DirectPlay != nullptr ? DirectPlay->HostLink() : MCHostLink::Up;
}

bool MCSessionManager::RoomTaken() const
{
    const std::shared_ptr<MCFidpSession> session = CurrentSession();
    // (An MCO battle's players come by MCO's relay too, and stay with the host they have.)
    return IsHost && session != nullptr && !Started(*session) && !HostsMcoBattle() && Internet != nullptr &&
           Internet->Hosting() && Internet->Refusal() == MCServiceRefusal::PlaceGone;
}

bool MCSessionManager::Started(const MCFidpSession& session) const
{
    return GameStarted || _SessionLocked || (session.SessionDesc.dwFlags & DPSESSION_NEWPLAYERSDISABLED) != 0;
}

bool MCSessionManager::LeaveHandsOn() const
{
    return HandsOn && DirectPlay != nullptr && DirectPlay->HasSuccessor();
}

bool MCSessionManager::ForgetSession()
{
    MCInSession = false;
    // Port-only (Redux HD, H010): what came of it while the window was held isn't the next session's.
    HeldInOrder.clear();

    if (CurrentSession() == nullptr || MyPlayer() == nullptr)
    {
        return false;
    }

    MyPlayerID = 0;
    IsHost = false;
    ServerID = 0;
    HasPlayerNumber = false;
    _CurrentSession.reset();
    _MyPlayer.reset();
    PlayersByLatency = {0, 1, 2, 3, 4, 5};
    return true;
}

bool MCSessionManager::LeaveSession()
{
    // Port-only (Redux HD): a join under way (BeginJoin) goes with the session it would have joined.
    CallOffJoin();
    const bool handOn = std::exchange(HandsOn, true);

    // Port-only (Redux HD; SPEC-mco-hosting.md): an internet game's MCO room goes with the session to its new host.
    if (handOn && IsHost && Internet != nullptr && !Internet->KeepsPlace() && DirectPlay != nullptr)
    {
        if (const std::optional<uint32_t> successor = DirectPlay->SuccessorPlayer(); successor.has_value())
        {
            MCMcoSeats::HandOn(*successor);
        }
    }

    if (!ForgetSession())
    {
        return false;
    }

    // Port-only (Redux HD): a host leaving hands its session on to another machine, as DirectPlay migrated a host
    // (MCDirectPlay::Leave), unless its battle is over (HandsOn).
    if (handOn)
    {
        DirectPlay->Leave();
    }
    else
    {
        DirectPlay->Close();
    }

    DestroyDirectPlayInterface();
    // Port (Redux HD): an internet game ends with its session (its links, its place on the service).
    EndInternet();
    CreateDirectPlayInterface();
    return true;
}

// ---- players and groups --------------------------------------------------------------------------------------------

int32_t MCSessionManager::CreatePlayer(std::string_view playerName)
{
    _SessionLocked = false;
    _NewPlayerNumbers.fill(0);
    const DPNAME dpName = OwnName(playerName);
    // Port: the original made two Win32 events here (DirectPlay signalled one on every arrival; nothing waited on
    // either).
    const uint32_t result = DirectPlay->CreatePlayer(MyPlayerID, dpName, PlayerData, 0);

    if (result != DP_OK)
    {
        MyPlayerID = 0;
        return static_cast<int32_t>(result);
    }

    PlayerCreated();
    return 0;
}

void MCSessionManager::PlayerCreated()
{
    MCInSession = true;

    {
        // Port fix (Redux HD): what this machine said once it had left its last session (a READY pressed as its host's game
        // went) waited for a number there, and this session's host heard it as said to it. It goes here, not in
        // LeaveSession, which it comes after; what is said from now until this session's number comes still goes to it.
        std::scoped_lock lock(CriticalSection);
        PreIDGroupMessages.clear();
        PreIDServerMessages.clear();
        // Port fix (Redux HD): and what came for it there before its number did: the next room's host may have the number
        // of the last one's, and was heard to say it.
        PreIDReceivedMessages.clear();
        // Port fix (Redux HD): and what it left there unread. A lost session's word, read in the next, lost that one too;
        // its own removal, which stays first in line until it leaves, kept everything said in the next one waiting.
        SystemMessages.clear();
        ApplicationMessages.clear();
    }

    {
        std::scoped_lock lock(_EmptyQueueLock);

        // Port fix (Redux HD): topped up. Each session added 900 more, kept until the game closed: 450 KB a rematch.
        while (_EmptyMessages.size() < MessagesKeptFree)
        {
            _EmptyMessages.push_back(std::make_shared<MCFidpMessage>(MyPlayerID, 0x200));
        }
    }

    if (IsHost)
    {
        ServerID = MyPlayerID;
        _ServerMessage.Value = MyPlayerID;
        HasPlayerNumber = true;
    }

    EnumeratePlayers(nullptr);
    GetGroups(nullptr);
}

void MCSessionManager::NewPlayerEnumeration(uint32_t playerID, const DPNAME& name, uint32_t flags)
{
    std::shared_ptr<MCFidpPlayer> player;

    {
        std::scoped_lock lock(CriticalSection);

        if (GetPlayer(playerID) != nullptr)
        {
            return;
        }

        player = Players.emplace_back(std::make_shared<MCFidpPlayer>(playerID, name, flags));
    }

    if (player->Id == MyPlayerID)
    {
        _MyPlayer = player;

        if (IsHost)
        {
            player->PlayerNumber = 0;
        }
    }
    else if (!LaunchedFromLobby)
    {
        if (!IsHost && HasPlayerNumber)
        {
            GivePlayerAnID(*player);
        }
    }
    else
    {
        for (int32_t i = 0; i < MaxLinkupPlayers; i++)
        {
            if (_NewPlayerNumbers[i] == playerID)
            {
                player->PlayerNumber = i;
                player->HasPlayerNumber = true;
            }
        }
    }
}

void MCSessionManager::NewGroupEnumeration(uint32_t groupID, const DPNAME& name, uint32_t flags)
{
    Groups.push_back(std::make_shared<MCFidpGroup>(groupID, name, flags));
}

std::shared_ptr<MCFidpGroup> MCSessionManager::GetGroup(uint32_t groupID)
{
    const auto found = std::ranges::find_if(Groups, [&](const auto& group) { return group->Id == groupID; });
    return found != Groups.end() ? *found : nullptr;
}

std::shared_ptr<MCFidpPlayer> MCSessionManager::GetPlayer(uint32_t playerID)
{
    const auto found = std::ranges::find_if(Players, [&](const auto& player) { return player->Id == playerID; });
    return found != Players.end() ? *found : nullptr;
}

std::shared_ptr<MCFidpPlayer> MCSessionManager::GetPlayerNumber(int32_t playerNumber)
{
    const auto found =
        std::ranges::find_if(Players, [&](const auto& player) { return player->PlayerNumber == playerNumber; });
    return found != Players.end() ? *found : nullptr;
}

const std::vector<std::shared_ptr<MCFidpPlayer>>& MCSessionManager::GetPlayers(std::shared_ptr<MCFidpSession> session)
{
    if (MyPlayerID == 0)
    {
        EnumeratePlayers(std::move(session));
    }

    return Players;
}

std::vector<std::shared_ptr<MCFidpPlayer>> MCSessionManager::OtherPlayers()
{
    std::vector<std::shared_ptr<MCFidpPlayer>> others;
    std::ranges::copy_if(GetPlayers(nullptr), std::back_inserter(others),
                         [this](const std::shared_ptr<MCFidpPlayer>& player)
                         { return player != nullptr && player->Id != MyPlayerID; });
    return others;
}

std::vector<uint32_t> MCSessionManager::OtherIds()
{
    std::vector<uint32_t> ids;
    std::ranges::transform(OtherPlayers(), std::back_inserter(ids), &MCFidpPlayer::Id);
    return ids;
}

void MCSessionManager::EnumeratePlayers(std::shared_ptr<MCFidpSession> session)
{
    // A list made again drops this machine's player too: the enumeration finds it again.
    _MyPlayer.reset();
    Players.clear();
    Assert(DirectPlay != nullptr, 0);
    Assert(CurrentConnection != MCNetProtocol::None, 0);
    const MCEnumPlayersCallback callback = [this](uint32_t id, uint32_t, const DPNAME& name, uint32_t flags)
    {
        NewPlayerEnumeration(id, name, flags);
        return true;
    };

    if (session == nullptr)
    {
        DirectPlay->EnumPlayers(callback, 0);
    }
    else
    {
        DirectPlay->EnumPlayers(session->SessionDesc.guidInstance, callback, DPENUMPLAYERS_SESSION);
    }

    if (const std::shared_ptr<MCFidpSession> current = CurrentSession(); current != nullptr)
    {
        current->SessionDesc.dwCurrentPlayers = static_cast<uint32_t>(Players.size());
    }
}

const std::vector<std::shared_ptr<MCFidpGroup>>& MCSessionManager::GetGroups(std::shared_ptr<MCFidpSession> session)
{
    Groups.clear();
    Assert(DirectPlay != nullptr, 0);
    Assert(CurrentConnection != MCNetProtocol::None, 0);
    const MCEnumPlayersCallback callback = [this](uint32_t id, uint32_t, const DPNAME& name, uint32_t flags)
    {
        NewGroupEnumeration(id, name, flags);
        return true;
    };

    if (session == nullptr)
    {
        DirectPlay->EnumGroups(callback, 0);
    }
    else
    {
        // Original behaviour: a listed session's groups are asked for with EnumPlayers (its players come back).
        DirectPlay->EnumPlayers(session->SessionDesc.guidInstance, callback, DPENUMPLAYERS_SESSION);
    }

    return Groups;
}

void MCSessionManager::CreateGroup(uint32_t& groupID, std::string_view groupName, std::span<const uint8_t> data,
                                   uint32_t flags)
{
    const DPNAME dpName{std::string(groupName), std::nullopt};
    DirectPlay->CreateGroup(groupID, dpName, {}, flags);
    auto group = std::make_shared<MCFidpGroup>(groupID, dpName, flags);

    if (!data.empty())
    {
        group->SetGroupData(data);
    }

    Groups.push_back(std::move(group));
    SetGroupData(groupID, data, 0);
}

bool MCSessionManager::AddPlayerToGroup(uint32_t groupID, uint32_t playerID)
{
    if (playerID == 0)
    {
        playerID = MyPlayerID;
    }

    const std::shared_ptr<MCFidpGroup> group = GetGroup(groupID);

    if (group == nullptr)
    {
        return false;
    }

    if (group->AddPlayer(playerID))
    {
        const std::shared_ptr<MCFidpPlayer> player = GetPlayer(playerID);

        if (player == nullptr)
        {
            return false;
        }

        player->JoinGroup(groupID);
    }

    DirectPlay->AddPlayerToGroup(groupID, playerID);
    return true;
}

bool MCSessionManager::RemovePlayerFromGroup(uint32_t groupID, uint32_t playerID)
{
    if (playerID == 0)
    {
        playerID = MyPlayerID;
    }

    const std::shared_ptr<MCFidpGroup> group = GetGroup(groupID);

    if (group == nullptr || !group->RemovePlayer(playerID))
    {
        return false;
    }

    const std::shared_ptr<MCFidpPlayer> player = GetPlayer(playerID);

    if (player == nullptr)
    {
        return false;
    }

    player->LeaveGroup(groupID);
    DirectPlay->DeletePlayerFromGroup(groupID, playerID);
    return true;
}

void MCSessionManager::SetGroupData(uint32_t groupID, std::span<const uint8_t> data, uint32_t flags) const
{
    if (!data.empty())
    {
        DirectPlay->SetGroupData(groupID, data, flags);
    }
}
