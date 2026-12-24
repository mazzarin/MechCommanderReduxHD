#pragma once

// The port's stand-in for DirectPlay 3 (dplay.h): the structures, constants and the one interface (IDirectPlay3A) the
// game's linkup layer uses, reimplemented over TCP/UDP (platform/MCSocket).
//
// How it works:
// - One machine hosts (Open with DPOPEN_CREATE). It listens on a TCP port and answers session queries on the same
//   UDP port. Every other machine connects to it over TCP: the host is the hub that numbers players and groups,
//   keeps the authoritative player/group/session state, and relays every message (a star, where DirectPlay was peer
//   to peer). Only the host's port needs to be reachable.
// - Each machine mirrors the state and turns the host's notifications into DirectPlay system messages
//   (DPSYS_CREATEPLAYERORGROUP, ...), which Receive hands out with the sender DPID_SYSMSG, as DirectPlay did. As in
//   DirectPlay, a machine gets no system message for what it did itself, and never receives its own sends.
// - EnumSessions sends a query (to the address given at InitializeConnection, or broadcast on the LAN when none) and
//   reports the sessions that answered recently (DirectPlay's asynchronous enumeration).
// - Everything is polled from the game's own calls (Receive, Send, EnumSessions, ...): no thread.
// - A session flagged DPSESSION_KEEPALIVE (the game's are) has the operating system watch each link to it
//   (MCSocket::KeepAlive): a machine that vanishes is dropped within about half a minute, as DirectPlay dropped it.
// - Port-only (Redux HD): a session flagged DPSESSION_MIGRATEHOST (the game's are) rolls over, as DirectPlay migrated
//   its host (SPEC-host-rollover.md). The hub numbers the machines as they join and shares them with the joiners: each
//   machine's build, the address it saw it at with the port the machine listens on from its join, and the hash of a
//   key the machine made. When the hub's link ends without the session ending (Close's), every joiner picks the same
//   new hub, the earliest-joined machine left whose build rolls over: that machine takes the session over as it stands
//   (its instance, players, groups and ids, numbered on from the highest) and the others connect to it and come back
//   as themselves, their key proving it (an internet game's reach it by the game's name, MCIceTransport). Each game
//   then hears the old hub's players leave (DPSYS_DESTROYPLAYERORGROUP, flagged DPPLAYER_SERVERPLAYER), and the new
//   hub's DPSYS_HOST, as DirectPlay's did. What the old hub hadn't relayed is lost; the game sends its guaranteed
//   messages again until answered. An internet game has a service that says who hosts it, and there no machine picks itself: the
//   next in line asks the service for the hub's game, as its link ends or once the service says the hub is away, takes
//   the session over with its yes alone, and the others come to it (SetHostService). A machine that can't reach the
//   new hub in time, a session whose hub is an older build, and an older build's joiner lose the session
//   (DPSYS_SESSIONLOST), as before.
// Differences from DirectPlay: every message is delivered in order (TCP), the guaranteed flag changes nothing; a host
// that closes the session ends it for everyone (Leave hands it over); only the TCP/IP and IPX connections exist
// (both are this transport; IPX means "search the LAN"); there is no lobby.
// The port's types hold their strings and data (DirectPlay's pointers are strings, spans and std::function callbacks),
// and a received system message gives offsets into itself where DirectPlay's held pointers into the receive buffer.

// Port: its GUIDs (_GUID) are the port's (platform/MCWin32Defs.h), included here for the files that build without the
// precompiled header (the tests' MCTest.cpp, which reaches this through the campaign menu's headers).
#include "platform/MCSocket.h"
#include "platform/MCWin32Defs.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

/// <summary>
/// Port-only (Redux HD): how often an internet game's service has said each thing of its host, as a guest heard it.
/// </summary>
struct MCHostWords
{
    /// <summary>The host's socket to the service has closed: its game gone, or that socket alone.</summary>
    int32_t Away = 0;
    /// <summary>Another guest has taken the game over as its host.</summary>
    int32_t Moved = 0;

    bool operator==(const MCHostWords&) const = default;
};

/// <summary>Port-only (Redux HD): what an internet game's service says of making this game its host (MCHostService::Ask).</summary>
enum class MCHostAnswer : uint8_t
{
    /// <summary>Not answered yet, and it still may.</summary>
    Awaited,
    /// <summary>This game is the host.</summary>
    Given,
    /// <summary>Not while the host is in, as far as the service can tell.</summary>
    Refused,
    /// <summary>
    /// No answer came: the question's connection ended, or none could be made. The service may have made this game the host
    /// all the same.
    /// </summary>
    Unanswered,
    /// <summary>Not this game, now or later: it has no place in the game any more.</summary>
    Never,
};

/// <summary>
/// Port-only (Redux HD): how a guest's link to its internet game's host stands, for its player to be told
/// (MCDirectPlay::HostLink).
/// </summary>
enum class MCHostLink : uint8_t
{
    /// <summary>Nothing to tell: it's up, or this machine hosts, or the game has no service to go by.</summary>
    Up,
    /// <summary>It has only just ended: a host who leaves is replaced within about a second.</summary>
    JustEnded,
    /// <summary>It ended a moment ago (MCDirectPlay::ReconnectingAfter), and this machine still tries to go on.</summary>
    Reconnecting,
};

/// <summary>
/// Port-only (Redux HD): an internet game's service, which alone says who hosts the game, as a guest goes by it
/// (MCDirectPlay::SetHostService).
/// </summary>
struct MCHostService
{
    /// <summary>What it has said of the host so far, asked at each pump; none with no service to go by.</summary>
    std::function<std::optional<MCHostWords>()> Words;
    /// <summary>
    /// Whether a silent host tells nothing now (the match's battle loads, when each game's thread stands still for seconds,
    /// a live host's too): what the service says is taken in, and waits.
    /// </summary>
    std::function<bool()> Loading;
    /// <summary>
    /// How long it's asked, the link to the host gone, before the session is lost; a machine that waits for the next in line
    /// gives that one as long.
    /// </summary>
    std::function<std::chrono::milliseconds()> AskFor;
    /// <summary>Asks it, once, to make this machine the game's host in the one's place.</summary>
    std::function<void()> Ask;
    /// <summary>Its answer to that; asked or not, Never once this machine's place in the game is gone for good.</summary>
    std::function<MCHostAnswer()> Answer;
};

/// <summary>DirectPlay's <c>DPNAME</c>: a player's or group's short and long name.</summary>
struct DPNAME
{
    /// <summary>The short name; none where DirectPlay's pointer was null.</summary>
    std::optional<std::string> ShortName;
    /// <summary>The long name; none where DirectPlay's pointer was null.</summary>
    std::optional<std::string> LongName;
};

/// <summary>DirectPlay's <c>DPSESSIONDESC2</c>: how a session is described when it is hosted, enumerated or joined.</summary>
struct DPSESSIONDESC2
{
    uint32_t dwSize = 0;
    /// <summary>DPSESSION_* flags.</summary>
    uint32_t dwFlags = 0;
    /// <summary>The session's own id.</summary>
    _GUID guidInstance{};
    /// <summary>The game's id (thisAppGUID).</summary>
    _GUID guidApplication{};
    uint32_t dwMaxPlayers = 0;
    uint32_t dwCurrentPlayers = 0;
    /// <summary>The session's name; none where DirectPlay's pointer was null.</summary>
    std::optional<std::string> SessionName;
    /// <summary>The password; none where DirectPlay's pointer was null (an enumerated session's always is).</summary>
    std::optional<std::string> Password;
    uint32_t dwReserved1 = 0;
    uint32_t dwReserved2 = 0;
    uint32_t dwUser1 = 0;
    uint32_t dwUser2 = 0;
    uint32_t dwUser3 = 0;
    uint32_t dwUser4 = 0;
};

/// <summary>DirectPlay's <c>DPCOMPOUNDADDRESSELEMENT</c>: one piece of a connection address.</summary>
struct DPCOMPOUNDADDRESSELEMENT
{
    _GUID guidDataType{};
    /// <summary>The piece (a service provider's GUID, a host name...).</summary>
    std::vector<uint8_t> Data;
};

/// <summary>DirectPlay's <c>DPMSG_GENERIC</c>: every system message starts with its DPSYS_* type.</summary>
struct DPMSG_GENERIC
{
    uint32_t dwType;
};

/// <summary>
/// A name inside a received system message (DirectPlay's <c>DPNAME</c> there): where its strings lie, as offsets from the
/// message's first byte, each null-terminated. Read it with <see cref="MCDirectPlayMessageName"/>.
/// </summary>
struct DPMSG_NAME
{
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwShortNameOffset;
    uint32_t dwLongNameOffset;
};

/// <summary>DirectPlay's <c>DPMSG_CREATEPLAYERORGROUP</c> (DPSYS_CREATEPLAYERORGROUP).</summary>
/// <remarks>
/// DirectPlay's layout, with offsets from the message's first byte where it had pointers into the receive buffer
/// (<c>dwDataOffset</c> 0: no data).
/// </remarks>
struct DPMSG_CREATEPLAYERORGROUP
{
    uint32_t dwType;
    /// <summary>DPPLAYERTYPE_PLAYER or DPPLAYERTYPE_GROUP.</summary>
    uint32_t dwPlayerType;
    uint32_t dpId;
    uint32_t dwCurrentPlayers;
    uint32_t dwDataOffset;
    uint32_t dwDataSize;
    DPMSG_NAME dpnName;
    uint32_t dpIdParent;
    uint32_t dwFlags;
};

/// <summary>DirectPlay's <c>DPMSG_DESTROYPLAYERORGROUP</c> (DPSYS_DESTROYPLAYERORGROUP).</summary>
/// <remarks>DirectPlay's layout, with offsets where it had pointers (0: no data).</remarks>
struct DPMSG_DESTROYPLAYERORGROUP
{
    uint32_t dwType;
    uint32_t dwPlayerType;
    uint32_t dpId;
    uint32_t dwLocalDataOffset;
    uint32_t dwLocalDataSize;
    uint32_t dwRemoteDataOffset;
    uint32_t dwRemoteDataSize;
    DPMSG_NAME dpnName;
    uint32_t dpIdParent;
    uint32_t dwFlags;
};

/// <summary>
/// DirectPlay's <c>DPMSG_ADDPLAYERTOGROUP</c> and <c>DPMSG_DELETEPLAYERFROMGROUP</c> (DPSYS_ADDPLAYERTOGROUP,
/// DPSYS_DELETEPLAYERFROMGROUP).
/// </summary>
/// <remarks>DirectPlay layout (32-bit): dwType +0x0, dpIdGroup +0x4, dpIdPlayer +0x8.</remarks>
struct DPMSG_ADDPLAYERTOGROUP
{
    uint32_t dwType;
    uint32_t dpIdGroup;
    uint32_t dpIdPlayer;
};

/// <summary>DirectPlay's <c>DPMSG_SETPLAYERORGROUPDATA</c> (DPSYS_SETPLAYERORGROUPDATA).</summary>
/// <remarks>DirectPlay's layout, with an offset where it had a pointer (0: no data).</remarks>
struct DPMSG_SETPLAYERORGROUPDATA
{
    uint32_t dwType;
    uint32_t dwPlayerType;
    uint32_t dpId;
    uint32_t dwDataOffset;
    uint32_t dwDataSize;
};

/// <summary>A session's description inside a received system message (DirectPlay's <c>DPSESSIONDESC2</c> there).</summary>
/// <remarks>DirectPlay's layout, with offsets where it had pointers (0: none).</remarks>
struct DPMSG_SESSIONDESC
{
    uint32_t dwSize;
    /// <summary>DPSESSION_* flags.</summary>
    uint32_t dwFlags;
    _GUID guidInstance;
    _GUID guidApplication;
    uint32_t dwMaxPlayers;
    uint32_t dwCurrentPlayers;
    uint32_t dwSessionNameOffset;
    uint32_t dwPasswordOffset;
    uint32_t dwReserved1;
    uint32_t dwReserved2;
    uint32_t dwUser1;
    uint32_t dwUser2;
    uint32_t dwUser3;
    uint32_t dwUser4;
};

/// <summary>DirectPlay's <c>DPMSG_SETSESSIONDESC</c> (DPSYS_SETSESSIONDESC).</summary>
/// <remarks>DirectPlay layout: dwType +0x0, dpDesc +0x4 (so dpDesc.dwFlags is at +0x8).</remarks>
struct DPMSG_SETSESSIONDESC
{
    uint32_t dwType;
    DPMSG_SESSIONDESC dpDesc;
};

/// <summary>The null-terminated string at <paramref name="offset"/> of a received system message (none for 0).</summary>
std::optional<std::string> MCDirectPlayMessageString(std::span<const uint8_t> message, uint32_t offset);

/// <summary>The names a received system message gives at <paramref name="name"/>.</summary>
DPNAME MCDirectPlayMessageName(std::span<const uint8_t> message, const DPMSG_NAME& name);

/// <summary>DirectPlay's error and success codes (HRESULTs), as the linkup layer compares them.</summary>
enum : uint32_t
{
    DP_OK = 0,
    DPERR_UNSUPPORTED = 0x80004001,
    DPERR_GENERIC = 0x80004005,
    DPERR_INVALIDPARAMS = 0x80070057,
    DPERR_ALREADYINITIALIZED = 0x88770005,
    DPERR_BUFFERTOOSMALL = 0x8877001e,
    DPERR_CANTCREATEGROUP = 0x88770032,
    DPERR_CANTCREATEPLAYER = 0x8877003c,
    DPERR_CANTCREATESESSION = 0x88770046,
    /// <summary>
    /// A join still under way (DirectPlay's answer to an Open with DPOPEN_RETURNSTATUS that hadn't connected yet), and
    /// port-only (Redux HD) the stand-in's to <see cref="MCOPEN_NOWAIT"/> and MCDirectPlay::BeginCreatePlayer.
    /// </summary>
    DPERR_CONNECTING = 0x88770212,
    DPERR_INVALIDOBJECT = 0x88770082,
    DPERR_INVALIDPLAYER = 0x88770096,
    DPERR_INVALIDGROUP = 0x8877009b,
    DPERR_NOCONNECTION = 0x887700aa,
    DPERR_NOMESSAGES = 0x887700be,
    DPERR_NOSESSIONS = 0x887700dc,
    DPERR_TIMEOUT = 0x887700f0,
    DPERR_USERCANCEL = 0x88770118,
    DPERR_CONNECTIONLOST = 0x8877012c,
    DPERR_SESSIONLOST = 0x88770136,
    DPERR_NONEWPLAYERS = 0x8877014a,
    DPERR_INVALIDPASSWORD = 0x88770154,
    DPERR_NOTLOBBIED = 0x8877042e
};

/// <summary>DirectPlay's system message types (<see cref="DPMSG_GENERIC::dwType"/>).</summary>
enum : uint32_t
{
    DPSYS_CREATEPLAYERORGROUP = 0x0003,
    DPSYS_DESTROYPLAYERORGROUP = 0x0005,
    DPSYS_ADDPLAYERTOGROUP = 0x0007,
    DPSYS_DELETEPLAYERFROMGROUP = 0x0021,
    DPSYS_SESSIONLOST = 0x0031,
    DPSYS_HOST = 0x0101,
    DPSYS_SETPLAYERORGROUPDATA = 0x0102,
    DPSYS_SETPLAYERORGROUPNAME = 0x0103,
    DPSYS_SETSESSIONDESC = 0x0104
};

/// <summary>DirectPlay's ids, flags and player types.</summary>
enum : uint32_t
{
    /// <summary>The sender of system messages, and Send's "every player".</summary>
    DPID_SYSMSG = 0,
    DPID_ALLPLAYERS = 0,

    DPPLAYERTYPE_GROUP = 0,
    DPPLAYERTYPE_PLAYER = 1,

    /// <summary>A player of the session's host. The host sets it on its own players and clears it on joiners'.</summary>
    DPPLAYER_SERVERPLAYER = 0x0001,

    DPOPEN_JOIN = 0x01,
    DPOPEN_CREATE = 0x02,
    DPOPEN_RETURNSTATUS = 0x80,
    /// <summary>
    /// Port-only (Redux HD): a join (DPOPEN_JOIN) doesn't wait for its connection to its host nor for its host's
    /// answer, which mustn't hold the game's thread: Open returns DPERR_CONNECTING while it's under way, and is called
    /// again with the same description, each call moving it along, until it returns DP_OK or why not
    /// (DPERR_NOCONNECTION once the host couldn't be connected to in a connection's time, DPERR_TIMEOUT once it has
    /// been silent as long as a join waits). Close calls it off.
    /// </summary>
    MCOPEN_NOWAIT = 0x10000,

    DPSESSION_NEWPLAYERSDISABLED = 0x0001,
    DPSESSION_MIGRATEHOST = 0x0004,
    DPSESSION_JOINDISABLED = 0x0020,
    DPSESSION_KEEPALIVE = 0x0040,
    DPSESSION_PASSWORDREQUIRED = 0x0400,

    DPENUMSESSIONS_AVAILABLE = 0x01,
    DPENUMSESSIONS_ALL = 0x02,
    DPENUMSESSIONS_ASYNC = 0x10,
    DPENUMSESSIONS_PASSWORDREQUIRED = 0x40,
    DPENUMSESSIONS_RETURNSTATUS = 0x80,
    /// <summary>
    /// Port-only: EnumSessions sends its question and reports what answered by then, without waiting for answers (those to
    /// it are reported by the next): a screen that searches every few seconds.
    /// </summary>
    MCENUMSESSIONS_NOWAIT = 0x10000,

    /// <summary>EnumSessions callback flag: the enumeration is over (the description is null).</summary>
    DPESC_TIMEDOUT = 0x01,

    DPENUMPLAYERS_SESSION = 0x80,

    DPRECEIVE_ALL = 0x01
};

/// <summary>DirectPlay's service provider and address-type GUIDs (the values MCX.EXE links, 0x00785a50...).</summary>
namespace MCDirectPlayGuids
{
    inline constexpr _GUID DPSPGUID_IPX{0x685bc400, 0x9d2c, 0x11cf, {0xa9, 0xcd, 0x00, 0xaa, 0x00, 0x68, 0x86, 0xe3}};
    inline constexpr _GUID DPSPGUID_TCPIP{0x36e95ee0, 0x8577, 0x11cf, {0x96, 0x0c, 0x00, 0x80, 0xc7, 0x53, 0x4e, 0x82}};
    inline constexpr _GUID DPSPGUID_SERIAL{
        0x0f1d6860, 0x88d9, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    inline constexpr _GUID DPSPGUID_MODEM{0x44eaa760, 0xcb68, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    inline constexpr _GUID DPAID_ServiceProvider{
        0x07d916c0, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    inline constexpr _GUID DPAID_INet{0xc4a54da0, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    inline constexpr _GUID DPAID_Phone{0x78ec89a0, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    inline constexpr _GUID DPAID_Modem{0xf6dcc200, 0xa2fe, 0x11d0, {0x9c, 0x4f, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    inline constexpr _GUID DPAID_ComPort{0xf2f0ce00, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
    /// <summary>The lobby's own service provider.</summary>
    inline constexpr _GUID DPSPGUID_LOBBY{0xd8d29744, 0x208a, 0x11d0, {0xbc, 0x9d, 0x00, 0xa0, 0x24, 0x29, 0x67, 0xb6}};
}

/// <summary>Whether two GUIDs are the same (the original's <c>memcmp(a, b, 16) == 0</c>).</summary>
inline bool MCSameGuid(const _GUID& a, const _GUID& b)
{
    return std::memcmp(&a, &b, sizeof(_GUID)) == 0;
}

/// <summary>
/// EnumConnections callback (LPDPENUMCONNECTIONSCALLBACK): a service provider, its connection data and its name;
/// returns whether to go on. What DirectPlay passed as the context is what the function captures.
/// </summary>
using MCEnumConnectionsCallback = std::function<bool(const _GUID& serviceProvider, std::span<const uint8_t> connection,
                                                     const DPNAME& name, uint32_t flags)>;
/// <summary>
/// EnumSessions callback (LPDPENUMSESSIONSCALLBACK2): a session, or with DPESC_TIMEDOUT in the flags the end of the
/// enumeration (the description is then empty, where DirectPlay's was null); returns whether to go on.
/// </summary>
using MCEnumSessionsCallback = std::function<bool(const DPSESSIONDESC2& desc, uint32_t flags)>;
/// <summary>EnumPlayers / EnumGroups callback (LPDPENUMPLAYERSCALLBACK2): returns whether to go on.</summary>
using MCEnumPlayersCallback = std::function<bool(uint32_t id, uint32_t playerType, const DPNAME& name, uint32_t flags)>;

/// <summary>
/// The stand-in for one IDirectPlay3A object: a connection, at most one open session, the players and groups of it,
/// and the messages received for this machine's players. See the top of this header.
/// </summary>
class MCDirectPlay
{
public:
    /// <summary>The TCP and UDP port a host listens on, unless the address says otherwise ("host:port").</summary>
    static constexpr uint16_t DefaultPort = 28800;
    /// <summary>The size of the connection data EnumConnections hands out and CreateCompoundAddress builds.</summary>
    static constexpr uint32_t ConnectionDataSize = 16 + 256;
    /// <summary>How long EnumSessions listens for answers after asking (unless MCENUMSESSIONS_NOWAIT).</summary>
    static constexpr uint64_t EnumListenMs = 60;

    MCDirectPlay();
    ~MCDirectPlay();

    MCDirectPlay(const MCDirectPlay&) = delete;
    MCDirectPlay& operator=(const MCDirectPlay&) = delete;

    /// <summary>
    /// The lobby's <c>CreateCompoundAddress</c>: packs the address <paramref name="elements"/> (a service provider
    /// and, for TCP/IP, the host's address) into the connection data <see cref="InitializeConnection"/> takes
    /// (<see cref="ConnectionDataSize"/> bytes).
    /// </summary>
    static std::vector<uint8_t> CreateCompoundAddress(std::span<const DPCOMPOUNDADDRESSELEMENT> elements);

    /// <summary>Lists the connections (TCP/IP and IPX) with their connection data.</summary>
    static uint32_t EnumConnections(const MCEnumConnectionsCallback& callback, uint32_t flags);

    /// <summary>Selects the connection described by <paramref name="connection"/> (from EnumConnections or CreateCompoundAddress).</summary>
    /// <returns>
    /// DP_OK, DPERR_ALREADYINITIALIZED, DPERR_INVALIDPARAMS (too short), or DPERR_UNSUPPORTED for a modem or serial
    /// connection.
    /// </returns>
    uint32_t InitializeConnection(std::span<const uint8_t> connection, uint32_t flags);

    /// <summary>
    /// Port-only (Redux HD): looks for the host at <paramref name="port"/> from now on, not its address's (an internet
    /// game's code says none: linkup/MCSessionManager's SearchAtHostPort). Nothing in a session, whose port is its own.
    /// </summary>
    void SearchAt(uint16_t port);

    /// <summary>
    /// Asks for sessions of <paramref name="desc"/>'s application and reports those that answered lately (waiting a
    /// moment for answers, unless MCENUMSESSIONS_NOWAIT), then calls <paramref name="callback"/> once more with
    /// DPESC_TIMEDOUT.
    /// </summary>
    uint32_t EnumSessions(const DPSESSIONDESC2& desc, uint32_t timeout, const MCEnumSessionsCallback& callback,
                          uint32_t flags);

    /// <summary>
    /// Hosts (DPOPEN_CREATE) or joins (DPOPEN_JOIN, an enumerated session) the session <paramref name="desc"/>; a join
    /// waits for its host's answer, unless <see cref="MCOPEN_NOWAIT"/>.
    /// </summary>
    uint32_t Open(const DPSESSIONDESC2& desc, uint32_t flags);

    /// <summary>
    /// Port-only (Redux HD), the tests: the high word of the ids each session this process hosts from now on gives out,
    /// from its low word 0 (none: one at random, as DirectPlay's), set on the thread that hosts. A test that reads ids
    /// out of messages' bytes fixes it, as a random one can match a message's other bytes. 0 is refused: it would give
    /// out 0 (everyone) and 1 (the server player).
    /// </summary>
    static void SetIdsHighWordForTests(std::optional<uint16_t> highWord);

    /// <summary>
    /// Port-only (Redux HD), the tests: this machine's waits go by <paramref name="clock"/>, in milliseconds (none: the
    /// computer's), for rules that take half a minute. A search that waits for its answers needs one that moves.
    /// </summary>
    void SetClockForTests(std::function<uint64_t()> clock);

    /// <summary>Leaves the session (a host ends it for everyone).</summary>
    uint32_t Close();

    /// <summary>
    /// Port-only (Redux HD): whether a host's closed session still holds its joiners' links open, for them to read that
    /// it ends (at most 2 s; <see cref="Pump"/> ends them). Destroyed meanwhile, it closes them at once.
    /// </summary>
    bool Lingering() const;

    /// <summary>
    /// Port-only (Redux HD): a joiner's host as it reached it ("address:port", the port the session's own, after a
    /// rollover too), while in its session; none otherwise. A guest found on the LAN joins its host's next room there
    /// (network/MCRoomEnd.h's REMATCH).
    /// </summary>
    std::optional<std::string> JoinedAddress() const;
    /// <summary>
    /// Port-only (Redux HD): a host's port, TCP and UDP, while it hosts a session; 0 otherwise. An internet game's MCO
    /// guests come in on it (network/MCMcoSeats.h).
    /// </summary>
    uint16_t HostPort() const;

    /// <summary>
    /// Port-only (Redux HD): leaves the session; a host's rolls over to another machine (see the top of this header)
    /// where Close ends it, as DirectPlay migrated a host that left.
    /// </summary>
    uint32_t Leave();

    /// <summary>
    /// Port-only (Redux HD), a joiner: its link to the hub has ended with the session going on: it is coming back to the
    /// machine taking over, or asking the games service to be it (<see cref="SetHostService"/>).
    /// </summary>
    bool RollingOver() const;

    /// <summary>
    /// Port-only (Redux HD), a joiner of an internet game (<see cref="SetHostService"/>): how its link to its host stands,
    /// the one place that says so: its player reads that the game is reconnecting (MCRoomEnd::ReconnectingLine) from
    /// <see cref="ReconnectingAfter"/> after the link's end until the session goes on, under this machine or another, or is
    /// lost. Up on a LAN and wherever no service says who hosts, whose games never say it.
    /// </summary>
    MCHostLink HostLink() const;

    /// <summary>How long that link has been gone before its player reads it: a host who leaves is replaced sooner.</summary>
    static constexpr std::chrono::milliseconds ReconnectingAfter{1500};

    /// <summary>
    /// Port-only (Redux HD), a host: whether another machine in its session takes the session over should this one leave
    /// (<see cref="Leave"/>): a build that rolls over, which takes connections.
    /// </summary>
    bool HasSuccessor() const;

    /// <summary>
    /// Port-only (Redux HD), a joiner whose hub has gone: the IPv4 address (host order) it reaches the machine taking
    /// over at, at that machine's own port. The hub shared it as <paramref name="sharedIp"/>, where the hub saw it; this
    /// machine reached the hub at <paramref name="hubIp"/>. A machine the hub saw over an internet game's link
    /// (0.0.0.0/8), or on its own loopback (127.0.0.0/8: a second copy of the game on the hub's computer) when this
    /// machine reached the hub from elsewhere, is reached where the hub was.
    /// </summary>
    static uint32_t RolloverIp(uint32_t sharedIp, uint32_t hubIp);

    /// <summary>
    /// Port-only (Redux HD): whether the machine a rollover goes to can be connected to now (<paramref name="ready"/>:
    /// an internet game's link to the game's new host open), asked before each try; none, at once. A machine then waits
    /// up to <paramref name="wait"/> for the machine taking over (an internet game's once its service has given it the
    /// game: <see cref="SetHostService"/>), and a new hub <paramref name="back"/> for each machine to come back.
    /// </summary>
    void SetRolloverReach(std::function<bool()> ready, std::chrono::milliseconds wait, std::chrono::milliseconds back);

    /// <summary>
    /// Port-only (Redux HD), a joiner of an internet game: the games service that says who hosts it
    /// (<paramref name="service"/>), whatever ends the link to the host. The next in line asks it for the game once told the
    /// host is away and without a byte from it for 5 seconds, or as its link to the host ends; it takes the session over
    /// with the service's yes alone. Until that comes nothing of the session changes, a goodbye of the host's among what
    /// waits. A no leaves the session as it is, its link to the host still up; with no answer it asks again every 2 seconds,
    /// after half a minute every 10, till the host is heard. That link gone, it asks again every 2 for
    /// <see cref="MCHostService::AskFor"/>, then loses the session (a question still out then has 5 seconds more for its
    /// answer). The others go to the machine the service has given the game to as soon as it says so, whatever the old host
    /// says; one whose link is gone waits for that as long as the next in line can still be given it, those 5 seconds too,
    /// and then loses the session.
    /// </summary>
    void SetHostService(MCHostService service);

    /// <summary>
    /// Port-only (Redux HD), before a join: this machine never takes the session over (its join takes no connections),
    /// for a game the session's other machines can't reach: one that reaches its host through a relay on its own
    /// computer (MCSessionManager::JoinsThroughThisComputer). A host whose every guest joined so has no successor
    /// (<see cref="HasSuccessor"/>), and its guests lose the session as it goes, as before the rollover.
    /// </summary>
    void NeverTakeOver();

    /// <summary>
    /// Creates a player of this machine with <paramref name="data"/> as its data; <paramref name="playerID"/> receives
    /// its id. (DirectPlay's event HANDLE, signalled on arrivals, has no counterpart.)
    /// </summary>
    uint32_t CreatePlayer(uint32_t& playerID, const DPNAME& name, std::span<const uint8_t> data, uint32_t flags);

    /// <summary>
    /// Port-only (Redux HD): <see cref="CreatePlayer"/> without a joiner's wait for its host's answer, which mustn't hold
    /// the game's thread: a joiner's request is sent (DPERR_CONNECTING) and its answer taken by
    /// <see cref="CreatedPlayer"/>; a host's player is made at once, as CreatePlayer makes it.
    /// </summary>
    uint32_t BeginCreatePlayer(uint32_t& playerID, const DPNAME& name, std::span<const uint8_t> data, uint32_t flags);

    /// <summary>
    /// Port-only (Redux HD): the player <see cref="BeginCreatePlayer"/> asked for, its answer looked for (the network's
    /// work done first): DPERR_CONNECTING while it hasn't come; then CreatePlayer's answer, the id in
    /// <paramref name="playerID"/>.
    /// </summary>
    uint32_t CreatedPlayer(uint32_t& playerID);

    /// <summary>
    /// Port, a joiner: the reason the host gave as it refused this machine's last player (DPERR_CANTCREATEPLAYER from
    /// <see cref="CreatePlayer"/>); empty when it gave none (a full room's, or an older host's).
    /// </summary>
    std::string LastRefusal() const;

    /// <summary>
    /// Port, the host: its say on each player a joiner asks to create, before anyone hears of it: the player's name and
    /// data in, and (Port-only, Redux HD) the IPv4 address (host order) its machine joined from; the reason for refusing
    /// it out (none: it is created). A refused joiner's game is told the reason with DPERR_CANTCREATEPLAYER (an older one
    /// reads only the code), and its link closes. None set: every player comes in.
    /// </summary>
    using Admission =
        std::function<std::optional<std::string>(std::string_view name, std::span<const uint8_t> data, uint32_t ip)>;
    void SetAdmission(Admission admission);
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "LET IN and the match"), a host: the session's name a joiner from the
    /// IPv4 address (host order) <paramref name="ip"/> is told as it joins; none: the session's own. MCO's relay helper
    /// takes a stock game's join only under its match's name ("MCO " and 12 hex digits).
    /// </summary>
    using JoinName = std::function<std::optional<std::string>(uint32_t ip)>;
    void SetJoinName(JoinName name);
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-launcher-route.md), a host: whether it takes a launcher's guest's sign-in
    /// (<see cref="MCLauncherSignIn"/>) from the IPv4 address (host order) <paramref name="ip"/>. Set, its answers to
    /// searches say that it does; none: it takes none, and says nothing.
    /// </summary>
    using SignIns = std::function<bool(uint32_t ip)>;
    void SetSignIns(SignIns takes);
    /// <summary>
    /// Port-only (Redux HD): whether the host of the listed session <paramref name="session"/> (its guidInstance) said it
    /// takes sign-ins (<see cref="SetSignIns"/>).
    /// </summary>
    bool TakesSignIns(const _GUID& session) const;
    /// <summary>
    /// Port-only (Redux HD), a host: <paramref name="places"/> held for players coming another way (an internet game's
    /// MCO players waiting, or let in and on their way: network/MCMcoSeats.h), taken at its door: a join past the most
    /// is refused as full, but one told the session under another name (<see cref="SetJoinName"/>: MCO's relay's, for
    /// whom they're held) may take a held place.
    /// </summary>
    void SetReserved(uint32_t places);
    /// <summary>
    /// Port-only (Redux HD), a host: the IPv4 address (host order) the machine of player <paramref name="playerID"/>
    /// joined from; none for the host's own players, or a player it doesn't know.
    /// </summary>
    std::optional<uint32_t> PlayerIp(uint32_t playerID) const;
    /// <summary>
    /// Port-only (Redux HD), a new hub: whether the machine of player <paramref name="playerID"/> is yet to come back
    /// to it after the rollover (its slot kept, with no connection: <see cref="PlayerIp"/> has no address for it yet).
    /// </summary>
    bool ComingBack(uint32_t playerID) const;
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "When the host leaves"), a host: a player of the machine that takes the
    /// session over should this one leave (<see cref="HasSuccessor"/>: the earliest joined that can, as every joiner
    /// picks it); none without one.
    /// </summary>
    std::optional<uint32_t> SuccessorPlayer() const;
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"), a host: the machine of player <paramref name="playerID"/>
    /// leaves the session <paramref name="grace"/> from now, if it hasn't by then (time for the host's word to reach it,
    /// and for its game to leave on its own). The session ends for it whichever way its link does: should the host go
    /// meanwhile, it takes nothing over. Whether the player is a joiner's.
    /// </summary>
    bool RemovePlayer(uint32_t playerID, std::chrono::milliseconds grace);

    /// <summary>Creates a group; <paramref name="groupID"/> receives its id.</summary>
    uint32_t CreateGroup(uint32_t& groupID, const DPNAME& name, std::span<const uint8_t> data, uint32_t flags);

    uint32_t AddPlayerToGroup(uint32_t groupID, uint32_t playerID);
    uint32_t DeletePlayerFromGroup(uint32_t groupID, uint32_t playerID);
    uint32_t SetGroupData(uint32_t groupID, std::span<const uint8_t> data, uint32_t flags);

    /// <summary>
    /// The host changes the session's description (flags, user words, name...); a description without a password
    /// keeps the old one.
    /// </summary>
    uint32_t SetSessionDesc(const DPSESSIONDESC2& desc, uint32_t flags);

    /// <summary>
    /// Port-only (Redux HD): <paramref name="name"/> is the session's name to whoever searches for it or joins it from now
    /// on (those in it aren't told): for a machine it rolled over to, whose game shows it under a name of its own.
    /// </summary>
    void NameSession(std::string_view name);

    /// <summary>Lists the players of the open session.</summary>
    uint32_t EnumPlayers(const MCEnumPlayersCallback& callback, uint32_t flags);

    /// <summary>Lists the players an enumerated session <paramref name="session"/> reported (DPENUMPLAYERS_SESSION).</summary>
    uint32_t EnumPlayers(const _GUID& session, const MCEnumPlayersCallback& callback, uint32_t flags);

    /// <summary>Lists the groups of the open session.</summary>
    uint32_t EnumGroups(const MCEnumPlayersCallback& callback, uint32_t flags);

    /// <summary>
    /// Sends <paramref name="data"/> from local player <paramref name="fromID"/> to a player, a group, or everyone
    /// (DPID_ALLPLAYERS). The sender never receives its own message.
    /// </summary>
    uint32_t Send(uint32_t fromID, uint32_t toID, uint32_t flags, std::span<const uint8_t> data);

    /// <summary>
    /// Takes the next message for this machine's players into <paramref name="data"/> (its size in
    /// <paramref name="size"/>): a player's message, or a system message (sender DPID_SYSMSG) laid out as a DPMSG_*
    /// structure followed by the strings and data its offsets name.
    /// </summary>
    /// <returns>DP_OK, DPERR_NOMESSAGES, or DPERR_BUFFERTOOSMALL (with <paramref name="size"/> set to what it needs).</returns>
    uint32_t Receive(uint32_t& fromID, uint32_t& toID, uint32_t flags, std::span<uint8_t> data, uint32_t& size);

    /// <summary>Does the network work that is due: accepts, reads, routes, answers queries, writes.</summary>
    void Pump();

    /// <summary>
    /// Whether <paramref name="playerID"/> is a player of the session's host (<see cref="DPPLAYER_SERVERPLAYER"/>).
    /// The host vouches for the sender of every message it relays, so this tells which messages came from the host.
    /// </summary>
    bool IsSessionHostPlayer(uint32_t playerID) const;

private:
    struct Impl;
    std::unique_ptr<Impl> _Impl;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): how far a host's game is over one network: the question a
/// search asks, sent to it a few times, each once the last was answered (or given up on), and the answers timed. The
/// host's frame's wait is in them, as it's in an order's.
/// </summary>
class MCSearchTimer
{
public:
    /// <summary>Asks the game of <paramref name="application"/> at <paramref name="host"/> over <paramref name="net"/>.</summary>
    MCSearchTimer(MCNetTransport& net, const MCSocket::Address& host, const _GUID& application);
    ~MCSearchTimer();
    MCSearchTimer(const MCSearchTimer&) = delete;
    MCSearchTimer& operator=(const MCSearchTimer&) = delete;

    /// <summary>Moves it along, never waiting: whether it has every answer it asks for.</summary>
    bool Update();
    /// <summary>The middle of the answers' round trips, in ms; none before they've all come.</summary>
    std::optional<double> Middle() const;

private:
    struct Impl;
    std::unique_ptr<Impl> _Impl;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-launcher-route.md): a guest's game started by MCO's launcher signs in to its
/// match over MCO's relay while it plays over our links. MCO's launcher ends a guest's game whose join its helper hasn't
/// seen answered in 45 seconds, and at once when the helper's connection ends: this makes the join the helper looks for
/// (a stock game's, its answers a host's that takes sign-ins: MCDirectPlay::SetSignIns), on a connection of its own to
/// the helper's port on this computer, and keeps it open, nothing more said on it. The helper keeps its own way to MCO's
/// relay alive.
/// </summary>
class MCLauncherSignIn
{
public:
    enum class Stage : uint8_t
    {
        Connecting,
        /// <summary>The join asked for, its answer awaited.</summary>
        Joining,
        /// <summary>The player asked for, its answer awaited.</summary>
        Naming,
        /// <summary>Signed in: the connection only kept.</summary>
        In,
        /// <summary>Refused, not answered in time, or its connection ended (<see cref="Why"/>).</summary>
        Failed,
    };

    /// <summary>Signs in to <paramref name="session"/>, as listed at the helper's <paramref name="port"/>.</summary>
    MCLauncherSignIn(uint16_t port, const DPSESSIONDESC2& session);
    ~MCLauncherSignIn();
    MCLauncherSignIn(const MCLauncherSignIn&) = delete;
    MCLauncherSignIn& operator=(const MCLauncherSignIn&) = delete;

    /// <summary>Moves it along, never waiting: how far it has got.</summary>
    Stage Update();
    /// <summary>Why it failed.</summary>
    const std::string& Why() const;

private:
    struct Impl;
    std::unique_ptr<Impl> _Impl;
};
