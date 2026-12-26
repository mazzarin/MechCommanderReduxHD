#pragma once

#include "MCTest.h"
#include "network/MCMcoRelay.h"
#include "platform/MCSocket.h"
#include "platform/MCTlsThreading.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

/// <summary>
/// A TLS server on this machine for the tests of what connects to one (McoRelayTests.cpp, CurlTests.cpp), and its
/// certificates.
/// </summary>
namespace MCTestTls
{
    // A test authority, a second one, and the localhost server's certificate (localhost, 127.0.0.1) the first signed
    // with its key: EC P-256, good from 8 Nov 2026 to 2126, made with OpenSSL for these tests alone.
    inline constexpr std::string_view TestAuthorityPem = R"(-----BEGIN CERTIFICATE-----
MIIBljCCATygAwIBAgIUKdqRjbJ6G6r1FowrNbxIsGbN3tswCgYIKoZIzj0EAwIw
KDEmMCQGA1UEAwwdUmVkdXggSEQgdGVzdCByZWxheSBhdXRob3JpdHkwIBcNMjYx
MTA4MDAwMDAwWhgPMjEyNjExMDgwMDAwMDBaMCgxJjAkBgNVBAMMHVJlZHV4IEhE
IHRlc3QgcmVsYXkgYXV0aG9yaXR5MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE
ah3j0/Dyg2GpuhwXcYvJB3d6C0up84Gi/XyPzl5j94Kj8lFiRe4KD+jxWJp+iPg8
OVfUy0J51CiDwj6+UgZpAKNCMEAwHQYDVR0OBBYEFMfNXqWSVIvU8if75eJDdXLw
m11qMA8GA1UdEwEB/wQFMAMBAf8wDgYDVR0PAQH/BAQDAgEGMAoGCCqGSM49BAMC
A0gAMEUCID1u/BHG+VshH0e4dmi+ukMoMUGT0Ewt29Rh0O1mQwMuAiEAvFz7LNxh
JlPaw0o6i83t4bsTn5FLI/LLwjDGZwhz6Do=
-----END CERTIFICATE-----
)";
    inline constexpr std::string_view OtherAuthorityPem = R"(-----BEGIN CERTIFICATE-----
MIIBlTCCATygAwIBAgIUCB6VAjKpnJzDtlocZfWcmECwkZQwCgYIKoZIzj0EAwIw
KDEmMCQGA1UEAwwdUmVkdXggSEQgdGVzdCBvdGhlciBhdXRob3JpdHkwIBcNMjYx
MTA4MDAwMDAwWhgPMjEyNjExMDgwMDAwMDBaMCgxJjAkBgNVBAMMHVJlZHV4IEhE
IHRlc3Qgb3RoZXIgYXV0aG9yaXR5MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE
FosAgiR9/Ac+bxK87iXhH5Y8841POLMooZhq/aC8SxrD/7gR9iy6tGUbtIDQgrOr
MPvsLkf3EzUnBNg5aMOjrqNCMEAwHQYDVR0OBBYEFEcUKyd8atd7cavto3x0xrjU
htYEMA8GA1UdEwEB/wQFMAMBAf8wDgYDVR0PAQH/BAQDAgEGMAoGCCqGSM49BAMC
A0cAMEQCIB1O/OI1Z1gYDJn7ocrG09fqqr+FASakC7GIucTzPfJ1AiAzs+ur5/82
HTC/6kbfqmwcozYJ092eFdUsUnFrH4onfQ==
-----END CERTIFICATE-----
)";
    inline constexpr std::string_view ServerPem = R"(-----BEGIN CERTIFICATE-----
MIIBjDCCATOgAwIBAgITdLv15BqmRp/cC9pnxo8Xa7yZsDAKBggqhkjOPQQDAjAo
MSYwJAYDVQQDDB1SZWR1eCBIRCB0ZXN0IHJlbGF5IGF1dGhvcml0eTAgFw0yNjEx
MDgwMDAwMDBaGA8yMTI2MTEwODAwMDAwMFowFDESMBAGA1UEAwwJbG9jYWxob3N0
MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAErVpfugAtHIEBtdRk9PSsFs9UfA8T
s4L93a03JcpfEgY3JOJz4uiIkIn3Xa2QtfYhNbq63CUvKKWN9hPo9NH0+qNOMEww
CQYDVR0TBAIwADAOBgNVHQ8BAf8EBAMCB4AwEwYDVR0lBAwwCgYIKwYBBQUHAwEw
GgYDVR0RBBMwEYIJbG9jYWxob3N0hwR/AAABMAoGCCqGSM49BAMCA0cAMEQCIFmK
zRcpooIbR8mPUlUeEu4yW/vM4uUGGfgjtv42IbGiAiAZ5mabS7ox3ySBly7LCEMU
G5Nf/TK5awnIxEnOh8bshg==
-----END CERTIFICATE-----
)";
    inline constexpr std::string_view ServerKeyPem = R"(-----BEGIN PRIVATE KEY-----
MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgYFrqJdyUxv155x7o
V9/Nitw/Yuir9rJgOalNO72rSpKhRANCAAStWl+6AC0cgQG11GT09KwWz1R8DxOz
gv3drTclyl8SBjck4nPi6IiQifddrZC19iE1urrcJS8opY32E+j00fT6
-----END PRIVATE KEY-----
)";
    inline constexpr std::string_view ServerName = "localhost";
    /// <summary>How long the test's server waits for its one connection, and its loop's longest wait.</summary>
    inline constexpr int ServerAcceptMs = 10000;
    inline constexpr int ServerLoopMs = 20;
    inline constexpr size_t EchoBytes = 4096;

    /// <summary>The bytes Mbed TLS parses PEM from: the text with its terminating NUL (a literal's).</summary>
    inline std::span<const unsigned char> PemBytes(std::string_view pem)
    {
        return std::span(reinterpret_cast<const unsigned char*>(pem.data()), pem.size() + 1);
    }

    /// <summary>
    /// In the hello, a TLS 1.2 server's first record: its version, after the record's 5 bytes and the message's 4; its
    /// session's length, after the version and 32 random bytes; the cipher suite is after that session.
    /// </summary>
    inline constexpr size_t HelloVersionAt = 9;
    inline constexpr size_t HelloSessionAt = HelloVersionAt + 2 + 32;

    /// <summary><paramref name="hello"/>, a TLS 1.2 server's, naming TLS 1.3 and a suite of its own instead.</summary>
    inline void ClaimTls13(std::span<uint8_t> hello)
    {
        const auto put = [hello](size_t at, uint16_t value)
        {
            hello[at] = static_cast<uint8_t>(value >> 8);
            hello[at + 1] = static_cast<uint8_t>(value);
        };

        put(HelloVersionAt, MBEDTLS_SSL_VERSION_TLS1_3);
        put(HelloSessionAt + 1 + hello[HelloSessionAt], MBEDTLS_TLS1_3_AES_128_GCM_SHA256);
    }

    /// <summary>The test server's connection, as Mbed TLS's callbacks reach it.</summary>
    struct MCServerSocket
    {
        MCSocketTransport& Sockets;
        MCSocket::Handle Socket;
        /// <summary>Whether the hello, still to be sent, is to name TLS 1.3 (<see cref="ClaimTls13"/>).</summary>
        bool ClaimsTls13;
    };

    inline int ServerSend(void* context, const unsigned char* data, size_t size)
    {
        MCServerSocket& server = *static_cast<MCServerSocket*>(context);
        std::vector<uint8_t> bytes(data, data + size);

        if (server.ClaimsTls13)
        {
            ClaimTls13(bytes);
        }

        const int sent = server.Sockets.Send(server.Socket, bytes);
        server.ClaimsTls13 = server.ClaimsTls13 && sent <= 0;
        return sent > 0 ? sent : sent == 0 ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
    }

    inline int ServerReceive(void* context, unsigned char* data, size_t size)
    {
        MCServerSocket& server = *static_cast<MCServerSocket*>(context);
        const int received = server.Sockets.Receive(server.Socket, std::span<uint8_t>(data, size));
        return received > 0 ? received : received == 0 ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_CONN_RESET;
    }

    /// <summary>
    /// A TLS server on 127.0.0.1 for one connection, with the test authority's certificate for localhost: it speaks
    /// <see cref="MCSetup::Alpn"/> (none: no protocol) and echoes what it's sent, or answers a request's head with
    /// <see cref="MCSetup::Answer"/> (or AnswerTo's) and ends; or, not <see cref="MCSetup::Speaks"/>,
    /// takes the connection and never answers; or, not <see cref="MCSetup::Reads"/>, never reads past the handshake, or
    /// past the request it answers, and leaves the connection open. <see cref="MCSetup::Proxy"/>: it's a proxy to itself,
    /// and first takes the CONNECT one is asked with.
    /// <see cref="MCSetup::Tls12"/>: it speaks nothing newer than TLS 1.2, and with <see cref="MCSetup::ClaimsTls13"/> its
    /// hello claims TLS 1.3 all the same. <see cref="MCSetup::Certificate"/> is what it shows instead, if any, a PEM of
    /// the same key's.
    /// </summary>
    class MCTlsServer
    {
    public:
        struct MCSetup
        {
            std::string Alpn{MCMcoRelay::Alpn};
            bool Speaks = true;
            bool Reads = true;
            bool Proxy = false;
            bool Tls12 = false;
            bool ClaimsTls13 = false;
            std::string Answer;
            /// <summary>What it answers instead, made from the request's head (a WebSocket's, whose key it answers).</summary>
            std::function<std::string(const std::string& head)> AnswerTo;
            std::string Certificate;
        };

        explicit MCTlsServer(MCSetup setup) : _Setup(std::move(setup))
        {
            MCStartTlsThreading();
            psa_crypto_init();
            _Listener = _Sockets.ListenTcpOn(MCSocket::LoopbackIp, 0);
            _Port = _Listener == MCSocket::InvalidHandle ? 0 : _Sockets.LocalPort(_Listener);
            _Thread = std::thread([this] { Run(); });
        }

        ~MCTlsServer()
        {
            _Stopping = true;
            _Thread.join();
            _Sockets.Close(_Listener);
        }

        MCTlsServer(const MCTlsServer&) = delete;
        MCTlsServer& operator=(const MCTlsServer&) = delete;

        uint16_t Port() const { return _Port; }

    private:
        /// <summary>The end of a request's head.</summary>
        static constexpr std::string_view HeadEnd = "\r\n\r\n";

        bool Wait(MCSocket::Handle socket, bool write) const
        {
            std::array<MCSocketTransport::MCWaiting, 1> waiting{MCSocketTransport::MCWaiting{socket, write}};
            MCSocketTransport::Wait(waiting, ServerLoopMs);
            return !_Stopping;
        }

        void Run()
        {
            MCSocket::Handle socket = MCSocket::InvalidHandle;
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ServerAcceptMs);

            while (socket == MCSocket::InvalidHandle && Wait(_Listener, false) &&
                   std::chrono::steady_clock::now() < until)
            {
                MCSocket::Address from;
                socket = _Sockets.AcceptTcp(_Listener, from);
            }

            if (socket != MCSocket::InvalidHandle && _Setup.Speaks)
            {
                Serve(socket);
            }

            while (socket != MCSocket::InvalidHandle && !_Setup.Speaks && Wait(socket, false))
            {
            }

            _Sockets.Close(socket);
        }

        void Serve(MCSocket::Handle socket)
        {
            mbedtls_entropy_context entropy;
            mbedtls_ctr_drbg_context random;
            mbedtls_x509_crt chain;
            mbedtls_pk_context key;
            mbedtls_ssl_config config;
            mbedtls_ssl_context ssl;
            mbedtls_entropy_init(&entropy);
            mbedtls_ctr_drbg_init(&random);
            mbedtls_x509_crt_init(&chain);
            mbedtls_pk_init(&key);
            mbedtls_ssl_config_init(&config);
            mbedtls_ssl_init(&ssl);
            std::array<const char*, 2> alpn{_Setup.Alpn.c_str(), nullptr};
            MCServerSocket connection{_Sockets, socket, _Setup.ClaimsTls13};
            const auto serverPem = PemBytes(_Setup.Certificate.empty() ? ServerPem : _Setup.Certificate);
            const auto authorityPem = PemBytes(TestAuthorityPem);
            const auto keyPem = PemBytes(ServerKeyPem);
            bool ready = mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0) == 0 &&
                         mbedtls_x509_crt_parse(&chain, serverPem.data(), serverPem.size()) == 0 &&
                         mbedtls_x509_crt_parse(&chain, authorityPem.data(), authorityPem.size()) == 0 &&
                         mbedtls_pk_parse_key(&key, keyPem.data(), keyPem.size(), nullptr, 0, mbedtls_ctr_drbg_random,
                                              &random) == 0 &&
                         mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                                     MBEDTLS_SSL_PRESET_DEFAULT) == 0;

            if (ready)
            {
                mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);

                if (_Setup.Tls12)
                {
                    mbedtls_ssl_conf_max_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
                }

                ready = mbedtls_ssl_conf_own_cert(&config, &chain, &key) == 0 &&
                        (_Setup.Alpn.empty() || mbedtls_ssl_conf_alpn_protocols(&config, alpn.data()) == 0) &&
                        mbedtls_ssl_setup(&ssl, &config) == 0;
            }

            if (ready && (!_Setup.Proxy || LetThrough(socket)))
            {
                mbedtls_ssl_set_bio(&ssl, &connection, &ServerSend, &ServerReceive, nullptr);
                int code = 0;

                while ((code = mbedtls_ssl_handshake(&ssl)) == MBEDTLS_ERR_SSL_WANT_READ ||
                       code == MBEDTLS_ERR_SSL_WANT_WRITE)
                {
                    if (!Wait(socket, code == MBEDTLS_ERR_SSL_WANT_WRITE))
                    {
                        break;
                    }
                }

                if (code == 0 && (!_Setup.Answer.empty() || _Setup.AnswerTo))
                {
                    Answer(ssl, socket);
                }
                else if (code == 0 && _Setup.Reads)
                {
                    Echo(ssl, socket);
                }

                // A relay that has stopped reading: what's sent waits in the sockets until they're full.
                while (code == 0 && !_Setup.Reads && !_Stopping)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(ServerLoopMs));
                }
            }

            mbedtls_ssl_free(&ssl);
            mbedtls_ssl_config_free(&config);
            mbedtls_pk_free(&key);
            mbedtls_x509_crt_free(&chain);
            mbedtls_ctr_drbg_free(&random);
            mbedtls_entropy_free(&entropy);
        }

        /// <summary>Takes a proxy's CONNECT and says the way through is made; false when none came.</summary>
        bool LetThrough(MCSocket::Handle socket)
        {
            constexpr std::string_view Through = "HTTP/1.1 200 Connection established\r\n\r\n";
            std::array<uint8_t, EchoBytes> bytes{};
            std::string head;

            while (!head.contains(HeadEnd))
            {
                const int read = Wait(socket, false) ? _Sockets.Receive(socket, bytes) : -1;

                if (read < 0)
                {
                    return false;
                }

                head.append(bytes.begin(), bytes.begin() + read);
            }

            return head.starts_with("CONNECT ") &&
                   _Sockets.Send(socket, {reinterpret_cast<const uint8_t*>(Through.data()), Through.size()}) ==
                       static_cast<int>(Through.size());
        }

        /// <summary>Reads what the client sent next; 0 or less at its end.</summary>
        int Read(mbedtls_ssl_context& ssl, MCSocket::Handle socket, std::span<unsigned char> bytes)
        {
            for (;;)
            {
                const int read = mbedtls_ssl_read(&ssl, bytes.data(), bytes.size());
                const bool waits = read == MBEDTLS_ERR_SSL_WANT_READ || read == MBEDTLS_ERR_SSL_WANT_WRITE;

                if (!waits || !Wait(socket, read == MBEDTLS_ERR_SSL_WANT_WRITE))
                {
                    return read;
                }
            }
        }

        /// <summary>Sends all of <paramref name="bytes"/>: false when the connection failed (or the server stops).</summary>
        bool Write(mbedtls_ssl_context& ssl, MCSocket::Handle socket, std::span<const unsigned char> bytes)
        {
            while (!bytes.empty())
            {
                const int took = mbedtls_ssl_write(&ssl, bytes.data(), bytes.size());

                if (took > 0)
                {
                    bytes = bytes.subspan(static_cast<size_t>(took));
                }
                else if ((took != MBEDTLS_ERR_SSL_WANT_READ && took != MBEDTLS_ERR_SSL_WANT_WRITE) ||
                         !Wait(socket, took == MBEDTLS_ERR_SSL_WANT_WRITE))
                {
                    return false;
                }
            }

            return true;
        }

        void Echo(mbedtls_ssl_context& ssl, MCSocket::Handle socket)
        {
            std::array<unsigned char, EchoBytes> bytes{};
            int read = 0;

            do
            {
                read = Read(ssl, socket, bytes);
            } while (read > 0 && Write(ssl, socket, std::span(bytes).first(static_cast<size_t>(read))));
        }

        /// <summary>Answers a request, once its head has come.</summary>
        void Answer(mbedtls_ssl_context& ssl, MCSocket::Handle socket)
        {
            std::array<unsigned char, EchoBytes> bytes{};
            std::string head;

            while (!head.contains(HeadEnd))
            {
                const int read = Read(ssl, socket, bytes);

                if (read <= 0)
                {
                    return;
                }

                head.append(bytes.begin(), bytes.begin() + read);
            }

            const std::string answer = _Setup.AnswerTo ? _Setup.AnswerTo(head) : _Setup.Answer;

            if (Write(ssl, socket, {reinterpret_cast<const unsigned char*>(answer.data()), answer.size()}) &&
                _Setup.Reads)
            {
                mbedtls_ssl_close_notify(&ssl);
            }
        }

        MCSetup _Setup;
        MCSocketTransport _Sockets;
        MCSocket::Handle _Listener = MCSocket::InvalidHandle;
        uint16_t _Port = 0;
        std::atomic<bool> _Stopping = false;
        std::thread _Thread;
    };
}
