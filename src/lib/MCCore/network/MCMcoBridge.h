#pragma once

#include "network/MCMcoApi.h"
#include "network/MCMcoRelay.h"
#include "platform/MCSocket.h"
#include "platform/MCTlsLink.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

class MCCarriedLink;

/// <summary>
/// Port-only (Redux HD): a game on this computer carried over MechCommander Online's match relay (network/MCMcoRelay.h),
/// as MCO's helper carries its own game: the game hosts or joins on this computer's loopback as a launcher's game does,
/// and the bridge passes its session query, the answer and its TCP connection over the relay. A guest's bridge listens
/// on 127.0.0.1 for its game (<c>-join 127.0.0.1:port</c>); a host's opens a connection to the relay for each guest the
/// relay pairs with it and passes that guest to the game's port as if it had come there.
/// </summary>
namespace MCMcoBridge
{
    /// <summary>A connection to the relay as the bridge uses it (TLS to MCO's relay; plain TCP in the tests).</summary>
    class MCStream
    {
    public:
        virtual ~MCStream() = default;

        /// <summary>The socket to wait on for something to read.</summary>
        virtual MCSocket::Handle Socket() const = 0;
        /// <summary>Whether bytes already received wait to be read.</summary>
        virtual bool Buffered() const = 0;
        /// <summary>What has arrived (without blocking): the bytes read, 0 for none, -1 once closed or failed.</summary>
        virtual int Read(std::span<uint8_t> data) = 0;
        /// <summary>Sends all of <paramref name="data"/> within <paramref name="timeoutMs"/>.</summary>
        virtual std::expected<void, std::string> Write(std::span<const uint8_t> data, int timeoutMs) = 0;
        /// <summary>
        /// Port-only (Redux HD): whether the game is quitting (MCTlsLink::MCSettings::Quit): a wait for the relay's
        /// answer gives up at once.
        /// </summary>
        virtual bool Quitting() const { return false; }
    };

    /// <summary>Opens a connection to the relay.</summary>
    using MCDial = std::function<std::expected<std::unique_ptr<MCStream>, std::string>()>;

    /// <summary>How long a connection to the relay and its handshake may take.</summary>
    inline constexpr int RelayConnectMs = 10000;

    /// <summary>
    /// Connections to MCO's relay: TLS with <paramref name="settings"/> (their ALPN the relay's). Port-only (Redux HD):
    /// its quit (MCTlsLink::MCSettings::Quit) ends the connection's making and the wait for the relay's answer.
    /// </summary>
    MCDial TlsDial(MCTlsLink::MCSettings settings);

    /// <summary>Told what happens (from the bridge's threads, so it must be safe to call from any).</summary>
    using MCNote = std::function<void(std::string_view)>;

    /// <summary>
    /// Port-only (Redux HD): a link of its own in the hosting game's network for a guest (platform/MCIceTransport's
    /// Carry), none when the game takes no more. Called from the bridge's threads.
    /// </summary>
    using MCCarry = std::function<std::shared_ptr<MCCarriedLink>()>;

    /// <summary>What a probe connection learns of the relay.</summary>
    struct MCProbed
    {
        /// <summary>The relay's epoch (MCO's server writes it into the match's ticket).</summary>
        std::string Epoch;
        /// <summary>
        /// Port-only (Redux HD): from the hello sent to the relay's answer heard, the connection and its TLS already
        /// made: this player's round trip to the match's relay, its ping as MCO shows it.
        /// </summary>
        std::chrono::duration<double, std::milli> RoundTrip{};
    };

    /// <summary>A probe connection to the relay: its epoch, and the round trip.</summary>
    std::expected<MCProbed, std::string> Probe(const MCDial& dial);

    /// <summary>What a bridge has carried, as it goes.</summary>
    struct MCCarried
    {
        std::atomic<uint64_t> DatagramsOut = 0;
        std::atomic<uint64_t> DatagramsIn = 0;
        std::atomic<uint64_t> BytesOut = 0;
        std::atomic<uint64_t> BytesIn = 0;
        /// <summary>A game's TCP connection is through to the game at the other end (a guest's, or any of a host's).</summary>
        std::atomic<bool> Through = false;
    };

    /// <summary>A guest's bridge: its game joins it at 127.0.0.1:<see cref="Port"/>.</summary>
    class MCGuest
    {
    public:
        /// <summary>
        /// Listens on 127.0.0.1 (TCP and UDP on one port) and joins the relay with the match's ticket; the relay
        /// answers once the host has taken the guest.
        /// </summary>
        static std::expected<std::unique_ptr<MCGuest>, std::string> Start(const MCDial& dial, std::string_view ticket,
                                                                          MCNote note);

        ~MCGuest();
        MCGuest(const MCGuest&) = delete;
        MCGuest& operator=(const MCGuest&) = delete;

        /// <summary>The port the game joins (<c>-join 127.0.0.1:port</c>).</summary>
        uint16_t Port() const;

        /// <summary>Whether it still carries the game (the relay hasn't closed it, nor <see cref="Stop"/>).</summary>
        bool Running() const;

        /// <summary>Whether the host's game has taken the game's connection.</summary>
        bool Connected() const;

        /// <summary>Why it stopped (empty while it runs, or when stopped).</summary>
        std::string Ended() const;

        const MCCarried& Carried() const;

        /// <summary>Stops carrying and closes everything (waits for its thread).</summary>
        void Stop();

    private:
        struct MCState;

        explicit MCGuest(std::unique_ptr<MCState> state);

        std::unique_ptr<MCState> _State;
    };

    /// <summary>A host's bridge: each guest the relay pairs with it reaches the game's port on this computer.</summary>
    class MCHost
    {
    public:
        /// <summary>
        /// Opens the host's control connection with the match's ticket; each guest it hears of gets a connection of its
        /// own, passed to the game at 127.0.0.1:<paramref name="gamePort"/>.
        /// </summary>
        static std::expected<std::unique_ptr<MCHost>, std::string> Start(const MCDial& dial, std::string_view ticket,
                                                                         uint16_t gamePort, MCNote note);

        /// <summary>
        /// Port-only (Redux HD): as above, but each guest reaches the hosting game in its own network, as a link of its
        /// own there (<paramref name="carry"/>), the game listening on <paramref name="gamePort"/> in it
        /// (SPEC-mco-hosting.md). The game's sockets are never this computer's.
        /// </summary>
        static std::expected<std::unique_ptr<MCHost>, std::string> Start(const MCDial& dial, std::string_view ticket,
                                                                         uint16_t gamePort, MCCarry carry, MCNote note);

        ~MCHost();
        MCHost(const MCHost&) = delete;
        MCHost& operator=(const MCHost&) = delete;

        /// <summary>Whether its control connection is open.</summary>
        bool Running() const;

        /// <summary>The guests it carries now.</summary>
        size_t Guests() const;

        /// <summary>Why it stopped (empty while it runs, or when stopped).</summary>
        std::string Ended() const;

        const MCCarried& Carried() const;

        /// <summary>Stops carrying every guest and closes everything (waits for their threads).</summary>
        void Stop();

    private:
        struct MCState;

        explicit MCHost(std::unique_ptr<MCState> state);

        std::unique_ptr<MCState> _State;
    };

    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): a launcher's game hosting an
    /// MCO battle on our games service too has its session in that game's network, where MCO's launcher and its helper
    /// can't reach it. This keeps the game's port on this computer's 127.0.0.1 for them: their session query, the
    /// answers, and each of their connections go into the game's network over one link of its own (<see cref="MCCarry"/>,
    /// made as first needed and again should the game end it), their ports kept, as if they'd come to the game's own
    /// sockets. Only this computer's own connections and datagrams are taken.
    /// </summary>
    class MCLoopback
    {
    public:
        /// <summary>
        /// Listens on 127.0.0.1:<paramref name="gamePort"/> (TCP and UDP) for the game listening on that port in its
        /// network; refused when the port can't be had.
        /// </summary>
        static std::expected<std::unique_ptr<MCLoopback>, std::string> Start(uint16_t gamePort, MCCarry carry,
                                                                             MCNote note);

        ~MCLoopback();
        MCLoopback(const MCLoopback&) = delete;
        MCLoopback& operator=(const MCLoopback&) = delete;

        /// <summary>The connections it carries now.</summary>
        size_t Connections() const;

        /// <summary>Stops: every connection closed, the link ended (waits for its thread).</summary>
        void Stop();

        /// <summary>
        /// The connections its one link takes at once: MCO's helper's for each of a full room's guests (a few each, as a
        /// guest link's), past an ICE link's few.
        /// </summary>
        static constexpr size_t StreamsPerGuest = 4;
        static constexpr size_t StreamsMost = StreamsPerGuest * (MCMcoApi::RoomMost - 1);

    private:
        struct MCState;

        explicit MCLoopback(std::unique_ptr<MCState> state);

        std::unique_ptr<MCState> _State;
    };

    /// <summary>A port free for both the host game's TCP and UDP on every interface, or 0.</summary>
    uint16_t FreeGamePort();

    /// <summary>
    /// Whether the game hosting on 127.0.0.1:<paramref name="gamePort"/> answers its session query (as MCO's launcher
    /// waits for its host's game before asking for the ticket), asking every so often for up to
    /// <paramref name="timeoutMs"/>.
    /// </summary>
    bool WaitForHostGame(uint16_t gamePort, int timeoutMs, const std::atomic<bool>& cancel);
}
