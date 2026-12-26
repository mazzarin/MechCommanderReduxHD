#include "stdafx.h"

// Port-only (Linux): the transfers over curl (MCHttpGetCurl.h, MCCurl.h) and the certificates they trust
// (MCCertificates.h), against servers on this machine. Windows' builds have no curl, so nothing of this; the Mac's have it
// in the tests alone.
#ifndef _WIN32

#include "../MCCertificates.h"
#include "../MCCurl.h"
#include "../MCHttpGetCurl.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestHost.h"
#include "MCTestTlsServer.h"
#include "MCTestTrust.h"
#include "MCTestVariable.h"
#include "platform/MCUtf8Path.h"
#include "update/MCHttpSource.h"

#include <mbedtls/md.h>

#include <fstream>
#include <stdexcept>
#include <thread>

namespace
{
    using namespace MCTestHosts;
    using namespace MCTestTls;
    using namespace std::chrono_literals;
    using MCHttpSource::MCUnreached;

    constexpr std::string_view TestGroup = "mc_curl";
    constexpr std::string_view FileName = "zips/file.zip";
    constexpr size_t FileBytes = 300'000;
    constexpr int HttpOk = 200;
    constexpr int HttpPartial = 206;
    constexpr int HttpFound = 302;
    constexpr int HttpNotFound = 404;
    /// <summary>Each step's wait for a host that answers nothing.</summary>
    constexpr auto SilentStep = 200ms;
    /// <summary>How soon a transfer cancelled or given up on ends, on a busy machine.</summary>
    constexpr auto EndsWithin = 5s;
    constexpr const char* HttpProxyVariable = "http_proxy";
    constexpr const char* HttpsProxyVariable = "https_proxy";
    /// <summary>The hosts reached without it: this machine, but where a test has its proxy used (MCTest.cpp's main).</summary>
    constexpr const char* NoProxyVariable = "no_proxy";
    constexpr const char* NoHost = "no-host.invalid";
    /// <summary>An address whose host no lookup finds.</summary>
    constexpr const char* UnknownHost = "https://redux-test.invalid/";
    /// <summary>A step's wait with room for the proxy's answer on a busy machine, within the server's own (5 s).</summary>
    constexpr auto TunnelStep = 2s;

    /// <summary>What a transfer passed on, and how it ended.</summary>
    struct MCFetched
    {
        std::expected<void, MCHttpSource::MCGetError> Done;
        MCGathered Reply;
        std::chrono::steady_clock::duration Took{};

        std::string Reason() const { return Done ? std::string() : Done.error().Reason; }
        /// <summary>Whether it failed with the host out of reach, and for this.</summary>
        bool Unreached(MCUnreached why) const { return !Done && Done.error().Unreachable && Done.error().Why == why; }
    };

    MCFetched Fetch(MCHttpSource::MCGet& transfer, const std::string& url, uint64_t from = 0)
    {
        MCFetched fetched;
        const auto start = std::chrono::steady_clock::now();
        fetched.Done = transfer.Get(url, from, fetched.Reply);
        fetched.Took = std::chrono::steady_clock::now() - start;
        return fetched;
    }

    std::string FileAt(const MCTestHost& host)
    {
        return host.Address() + std::string(FileName);
    }

    std::string SecureAddress(std::string_view host, const MCTestTls::MCTlsServer& server)
    {
        return std::format("https://{}:{}/release.json", host, server.Port());
    }

    /// <summary>An answer with a body, for a server that takes its answers written out.</summary>
    std::string Answer(std::string_view body)
    {
        return std::format("HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}", body.size(), body);
    }

    /// <summary>
    /// A certificate for localhost signed with its own key, the test server's, good between two times
    /// ("YYYYMMDDhhmmss").
    /// </summary>
    std::string SelfSigned(const char* from, const char* until)
    {
        constexpr const char* Name = "CN=localhost";
        constexpr size_t MostPem = 4096;
        MCStartTlsThreading();
        psa_crypto_init();
        mbedtls_entropy_context entropy;
        mbedtls_ctr_drbg_context random;
        mbedtls_pk_context key;
        mbedtls_x509write_cert certificate;
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&random);
        mbedtls_pk_init(&key);
        mbedtls_x509write_crt_init(&certificate);
        mbedtls_x509write_crt_set_version(&certificate, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&certificate, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&certificate, &key);
        mbedtls_x509write_crt_set_issuer_key(&certificate, &key);
        std::array<unsigned char, 1> serial{1};
        std::array<unsigned char, MostPem> pem{};
        const auto keyPem = MCTestTls::PemBytes(MCTestTls::ServerKeyPem);
        const bool made =
            mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0) == 0 &&
            mbedtls_pk_parse_key(&key, keyPem.data(), keyPem.size(), nullptr, 0, mbedtls_ctr_drbg_random, &random) ==
                0 &&
            mbedtls_x509write_crt_set_serial_raw(&certificate, serial.data(), serial.size()) == 0 &&
            mbedtls_x509write_crt_set_validity(&certificate, from, until) == 0 &&
            mbedtls_x509write_crt_set_subject_name(&certificate, Name) == 0 &&
            mbedtls_x509write_crt_set_issuer_name(&certificate, Name) == 0 &&
            mbedtls_x509write_crt_pem(&certificate, pem.data(), pem.size(), mbedtls_ctr_drbg_random, &random) == 0;
        mbedtls_x509write_crt_free(&certificate);
        mbedtls_pk_free(&key);
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&entropy);
        REQUIRE(made);
        return reinterpret_cast<const char*>(pem.data());
    }
}

TEST_CASE("curl: a hosted file comes whole, or from a byte on with its status and range; a missing one's answer is "
          "told as it is")
{
    const std::string file = Bytes(FileBytes);
    MCTestHost host({{std::string(FileName), file}});
    const auto transfer = MCMakeCurlGet();
    const MCFetched whole = Fetch(*transfer, FileAt(host));
    CHECK_EQ(whole.Reason(), std::string());
    CHECK_EQ(whole.Reply.Code, HttpOk);
    CHECK_EQ(whole.Reply.ContentRange, std::string());
    CHECK(whole.Reply.Text == file);

    constexpr uint64_t From = 100'000;
    const MCFetched part = Fetch(*transfer, FileAt(host), From);
    CHECK_EQ(part.Reason(), std::string());
    CHECK_EQ(part.Reply.Code, HttpPartial);
    CHECK_EQ(part.Reply.ContentRange, std::format("bytes {}-{}/{}", From, FileBytes - 1, FileBytes));
    CHECK(part.Reply.Text == file.substr(From));

    // The transfer before asked for a part: this one doesn't.
    const MCFetched missing = Fetch(*transfer, host.Address() + "zips/none.zip");
    CHECK_EQ(missing.Reason(), std::string());
    CHECK_EQ(missing.Reply.Code, HttpNotFound);
    CHECK_EQ(host.Ranges(), std::vector<std::string>({"", std::format("bytes={}-", From), ""}));
}

TEST_CASE("curl: the release's source over it resumes a download cut off from where it stopped")
{
    const std::string file = Bytes(FileBytes);
    MCTestHost host({{std::string(FileName), file}});
    auto source = MCHttpSource::Make(host.Address(), [] { return MCMakeCurlGet(); });
    REQUIRE(source.has_value());
    const MCScratchFolder folder(TestGroup, "resume");
    const std::filesystem::path to = folder.Path() / "file.zip";
    constexpr int64_t CutBytes = 100'000;
    host.CutAfter(CutBytes);
    const auto passed = (*source)->Fetch(FileName, to, file.size(),
                                         [&](std::span<const char> bytes)
                                         {
                                             host.Passed(bytes.size());
                                             return true;
                                         });
    CHECK_EQ(passed.error_or(""), std::string());
    std::ifstream written(to, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(written), {}) == file);
    CHECK_EQ(host.Ranges(), std::vector<std::string>({"", std::format("bytes={}-", CutBytes)}));
}

TEST_CASE("curl: a redirect is followed, and only the answer it leads to is told")
{
    const std::string file = Bytes(FileBytes);
    MCTestHost holds({{std::string(FileName), file}});
    MCTestHost sendsOn({});
    sendsOn.Redirect(std::string(FileName), FileAt(holds));
    constexpr uint64_t From = 1000;
    const auto transfer = MCMakeCurlGet();
    const MCFetched fetched = Fetch(*transfer, FileAt(sendsOn), From);
    CHECK_EQ(fetched.Reason(), std::string());
    CHECK_EQ(fetched.Reply.Statuses, 1);
    CHECK_EQ(fetched.Reply.Code, HttpPartial);
    CHECK(fetched.Reply.Text == file.substr(From));
    CHECK_EQ(holds.Ranges(), std::vector<std::string>({std::format("bytes={}-", From)}));
}

TEST_CASE("curl: a POST sends its body whole with its own headers, and a redirect is its answer, never followed")
{
    constexpr std::string_view Said = R"({"success":true})";
    MCPostServer server({Answer(Said),
                         "HTTP/1.1 302 Found\r\nLocation: /elsewhere\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                         Answer(Said)});
    const auto transfer = MCMakeCurlGet();
    // A NUL in it: its length says where it ends.
    const MCHttpSource::MCPost post{.ContentType = "application/x-www-form-urlencoded",
                                    .Body = std::string("action=login\0&password=a+b%26c", 30),
                                    .UserAgent = "MechCommanderReduxHD/1 (Linux)"};
    MCGathered first;
    REQUIRE(transfer->Post(server.Address("/chat_api.php"), post, first));
    CHECK_EQ(first.Code, HttpOk);
    CHECK_EQ(first.Text, std::string(Said));

    MCGathered moved;
    REQUIRE(transfer->Post(server.Address("/account_api.php"), post, moved));
    CHECK_EQ(moved.Code, HttpFound);

    // A GET after it is one again, with the game's own name.
    const MCFetched got = Fetch(*transfer, server.Address("/after"));
    CHECK_EQ(got.Reason(), std::string());

    const std::vector<std::string> requests = server.Requests();
    REQUIRE_EQ(requests.size(), size_t{3});
    const std::string head = Lower(requests[0].substr(0, requests[0].find("\r\n\r\n")));
    const MCTest::Scope scope("the request: " + requests[0]);
    CHECK(requests[0].starts_with("POST /chat_api.php HTTP/1.1\r\n"));
    CHECK(head.contains("\r\ncontent-type: application/x-www-form-urlencoded"));
    CHECK(head.contains("\r\nuser-agent: mechcommanderreduxhd/1 (linux)"));
    CHECK(head.contains("\r\naccept: application/json"));
    CHECK(head.contains("\r\naccept-encoding: identity"));
    CHECK(!head.contains("\r\nexpect:"));
    CHECK(requests[0].ends_with("\r\n\r\n" + post.Body));
    CHECK(requests[1].starts_with("POST /account_api.php HTTP/1.1\r\n"));
    CHECK(requests[2].starts_with("GET /after HTTP/1.1\r\n"));
    CHECK(Lower(requests[2]).contains("\r\nuser-agent: mechcommander redux\r\n"));
}

TEST_CASE("curl: a POST whose connection ends with no answer isn't sent again, though a connection was kept from "
          "before; a GET is")
{
    constexpr std::string_view Kept = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
    const auto path = [](const std::string& request) { return request.substr(0, request.find(" HTTP/")); };
    MCPostServer server({std::string(Kept), "", std::string(Kept), "", std::string(Kept)});
    const auto transfer = MCMakeCurlGet();
    CHECK_EQ(Fetch(*transfer, server.Address("/check")).Reason(), std::string());

    MCGathered dropped;
    const auto posted = transfer->Post(server.Address("/create"), {.ContentType = "text/plain", .Body = "x"}, dropped);
    CHECK(!posted.has_value());
    CHECK_EQ(dropped.Statuses, 0);

    CHECK_EQ(Fetch(*transfer, server.Address("/after")).Reason(), std::string());
    CHECK_EQ(Fetch(*transfer, server.Address("/again")).Reason(), std::string());

    std::vector<std::string> paths;
    std::ranges::transform(server.Requests(), std::back_inserter(paths), path);
    CHECK_EQ(paths, std::vector<std::string>({"GET /check", "POST /create", "GET /after", "GET /again", "GET /again"}));
}

TEST_CASE("curl: a POST that may be sent twice goes on the connection kept from before, and again when that one ends "
          "with no answer; any other opens its own")
{
    constexpr std::string_view Kept = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
    MCPostServer server(
        {std::string(Kept), std::string(Kept), std::string(Kept), "", std::string(Kept), std::string(Kept)});
    const auto transfer = MCMakeCurlGet();
    const auto post = [&](bool repeatable)
    {
        MCGathered reply;
        const auto posted = transfer->Post(server.Address("/poll"),
                                           {.ContentType = "text/plain", .Body = "x", .Repeatable = repeatable}, reply);
        return posted.has_value() && reply.Statuses == 1;
    };

    CHECK(post(true));
    CHECK(post(true));
    CHECK(post(true));
    CHECK_EQ(server.Connections(), size_t{1});

    // The kept one ends with no answer: sent again, on a new one.
    CHECK(post(true));
    CHECK_EQ(server.Requests().size(), size_t{5});
    CHECK_EQ(server.Connections(), size_t{2});

    CHECK(post(false));
    CHECK_EQ(server.Connections(), size_t{3});
}

TEST_CASE("curl: a host whose headers come slowly, a few bytes at a time, isn't given up on while they come")
{
    // One header longer in all than the wait for each step, each piece a tenth of it.
    constexpr auto HeadStep = 3000ms;
    constexpr auto PieceWait = 300ms;
    constexpr int Pieces = 12;
    const std::string file = Bytes(FileBytes);
    MCTestHost host({{std::string(FileName), file}});
    host.SlowHead(Pieces, PieceWait);
    const auto transfer = MCMakeCurlGet(HeadStep);
    const MCFetched slow = Fetch(*transfer, FileAt(host));
    CHECK_EQ(slow.Reason(), std::string());
    CHECK(slow.Reply.Text == file);
    CHECK(slow.Took > HeadStep);
}

TEST_CASE("curl: a cancel from another thread ends a transfer under way at once, and every later one")
{
    MCTestHost host({{std::string(FileName), Bytes(FileBytes)}});
    host.StallAfter(static_cast<int64_t>(FileBytes / 2));
    const auto transfer = MCMakeCurlGet();
    // (One that ends before it asks fails the test, not the wait.)
    std::atomic<bool> ended = false;
    std::thread canceller(
        [&]
        {
            while (host.Asked(FileName) == 0 && !ended)
            {
                std::this_thread::sleep_for(PollTime);
            }

            transfer->Cancel();
        });
    const MCFetched cancelled = Fetch(*transfer, FileAt(host));
    ended = true;
    canceller.join();
    CHECK_EQ(cancelled.Reason(), std::string("stopped"));
    CHECK(!cancelled.Done.error().Unreachable);
    CHECK(cancelled.Took < EndsWithin);
    CHECK_EQ(Fetch(*transfer, FileAt(host)).Reason(), std::string("stopped"));
    CHECK_EQ(host.Asked(FileName), size_t{1});
}

TEST_CASE("curl: a host that answers nothing, or stops partway, is given up on after a step's wait; one that's slow "
          "but goes on isn't")
{
    const std::string file = Bytes(FileBytes);
    MCTestHost host({{std::string(FileName), file}});
    const auto transfer = MCMakeCurlGet(SilentStep);
    host.SilentNext(1);
    const MCFetched silent = Fetch(*transfer, FileAt(host));
    CHECK(silent.Unreached(MCUnreached::Network));
    CHECK(silent.Reason().ends_with("(libcurl error 28)"));
    CHECK(silent.Took >= SilentStep);
    CHECK(silent.Took < EndsWithin);

    host.StallAfter(static_cast<int64_t>(FileBytes / 2));
    const MCFetched stalled = Fetch(*transfer, FileAt(host));
    CHECK(stalled.Unreached(MCUnreached::Network));
    CHECK_EQ(stalled.Reply.Text.size(), FileBytes / 2);
    CHECK(stalled.Took < EndsWithin);

    // Eight pieces, half a step apart: four steps' time in all.
    constexpr size_t Pieces = 8;
    host.Pace(FileBytes / Pieces + 1, SilentStep / 2);
    const MCFetched slow = Fetch(*transfer, FileAt(host));
    CHECK_EQ(slow.Reason(), std::string());
    CHECK(slow.Reply.Text == file);
    CHECK(slow.Took > SilentStep * 2);
}

TEST_CASE("curl: a connection refused, one dropped, a name not found and an answer that isn't HTTP are the network's; "
          "a proxy that doesn't answer is told apart; an address that isn't one isn't the host's fault")
{
    const auto transfer = MCMakeCurlGet();
    const std::string nowhere = std::format("http://127.0.0.1:{}/", ClosedPort());
    const MCFetched refused = Fetch(*transfer, nowhere);
    CHECK(refused.Unreached(MCUnreached::Network));
    CHECK(refused.Reason().ends_with("(libcurl error 7)"));

    MCTestHost host({{std::string(FileName), Bytes(FileBytes)}});
    host.DropNext(1);
    CHECK(Fetch(*transfer, FileAt(host)).Unreached(MCUnreached::Network));

    {
        // Looked up here, whatever proxy the environment names.
        const MCVariable direct(NoProxyVariable, "*");
        CHECK(Fetch(*transfer, UnknownHost).Unreached(MCUnreached::Network));
    }

    MCPostServer garbled({"what is this? it isn't an answer to anything\r\n\r\n"});
    CHECK(Fetch(*transfer, garbled.Address("/")).Unreached(MCUnreached::Network));

    {
        const MCVariable proxy(HttpProxyVariable, nowhere);
        const MCVariable forAll(NoProxyVariable, NoHost);
        CHECK(Fetch(*transfer, FileAt(host)).Unreached(MCUnreached::Proxy));
    }

    // One that passes nothing on is to blame too, but not one that had begun to.
    {
        const MCVariable proxy(HttpProxyVariable, host.Root());
        const MCVariable forAll(NoProxyVariable, NoHost);
        const auto brief = MCMakeCurlGet(SilentStep);
        host.SilentNext(1);
        CHECK(Fetch(*brief, FileAt(host)).Unreached(MCUnreached::Proxy));
        host.StallAfter(static_cast<int64_t>(FileBytes / 2));
        const MCFetched stalled = Fetch(*brief, FileAt(host));
        CHECK_EQ(stalled.Reply.Code, HttpOk);
        CHECK(stalled.Unreached(MCUnreached::Network));
    }

    // One that made the way through to a host that then says nothing.
    {
        MCPostServer tunnel({"HTTP/1.1 200 Connection established\r\n\r\n"});
        const MCVariable proxy(HttpsProxyVariable, tunnel.Address(""));
        const MCVariable forAll(NoProxyVariable, NoHost);
        CHECK(Fetch(*MCMakeCurlGet(TunnelStep), UnknownHost).Unreached(MCUnreached::Network));
        REQUIRE(tunnel.Requests().size() == 1);
        CHECK(tunnel.Requests().front().starts_with("CONNECT "));
    }

    for (const char* const wrong : {"http://", "ftp://127.0.0.1/file", "file:///etc/hosts"})
    {
        const MCTest::Scope scope(wrong);
        const MCFetched failed = Fetch(*transfer, wrong);
        REQUIRE(!failed.Done);
        CHECK(!failed.Done.error().Unreachable);
        CHECK_EQ(failed.Reply.Statuses, 0);
        CHECK_EQ(failed.Reply.Text, std::string());
    }
}

TEST_CASE("curl: a reply that wants no more ends the transfer without a failure, and what one throws comes back to "
          "the caller; the next transfer is whole")
{
    /// Stops, or throws, at the first bytes.
    class MCAtFirst final : public MCHttpSource::MCReply
    {
    public:
        explicit MCAtFirst(bool throws) : _Throws(throws) {}

        bool Status(int /*status*/, std::string_view /*contentRange*/) override { return true; }

        bool Body(std::span<const char> /*bytes*/) override
        {
            ++Pieces;

            if (_Throws)
            {
                throw std::runtime_error("no room");
            }

            return false;
        }

        int Pieces = 0;

    private:
        bool _Throws;
    };

    const std::string file = Bytes(FileBytes);
    MCTestHost host({{std::string(FileName), file}});
    const auto transfer = MCMakeCurlGet();
    MCAtFirst stops(false);
    CHECK(transfer->Get(FileAt(host), 0, stops).has_value());
    CHECK_EQ(stops.Pieces, 1);

    MCAtFirst throws(true);
    std::string caught;

    try
    {
        CHECK(!transfer->Get(FileAt(host), 0, throws).has_value());
    }
    catch (const std::runtime_error& error)
    {
        caught = error.what();
    }

    CHECK_EQ(caught, std::string("no room"));
    CHECK_EQ(throws.Pieces, 1);
    CHECK(Fetch(*transfer, FileAt(host)).Reply.Text == file);
}

TEST_CASE("curl: without a file of trusted certificates nothing is connected to, and the one the environment names is "
          "used or none")
{
    const MCScratchFolder folder(TestGroup, "no-certificates");
    MCTestHost host({{std::string(FileName), Bytes(FileBytes)}});
    const auto transfer = MCMakeCurlGet();
    const std::filesystem::path empty = folder.Path() / "empty.pem";
    std::ofstream(empty).close();

    for (const std::filesystem::path& path : {folder.Path() / "none.pem", empty, folder.Path()})
    {
        const MCTest::Scope scope(MCFileSystem::ToUtf8(path));
        const MCVariable named(MCCertificates::FileVariable, MCFileSystem::ToUtf8(path));
        CHECK(!MCCertificates::File().has_value());

        for (const std::string& url : {FileAt(host), std::string("https://127.0.0.1/")})
        {
            const MCFetched failed = Fetch(*transfer, url);
            CHECK(failed.Reason().contains(MCCertificates::Missing));
            CHECK(!failed.Done && !failed.Done.error().Unreachable);
        }
    }

    CHECK_EQ(host.Paths().size(), size_t{0});

    const MCTrusting trusting(folder, MCTestTls::TestAuthorityPem);
    CHECK_EQ(MCCertificates::File().value_or(""), MCFileSystem::ToUtf8(folder.Path() / "trusted.pem"));
    CHECK_EQ(Fetch(*transfer, FileAt(host)).Reason(), std::string());
}

TEST_CASE("curl: a server is trusted only with a certificate of a trusted authority's, for its own name; one refused "
          "is the network's, but for one out of date, the clock's")
{
    using MCTestTls::MCTlsServer;
    constexpr std::string_view Said = "{}";
    const std::string answer = Answer(Said);
    const MCScratchFolder folder(TestGroup, "trust");
    const auto transfer = MCMakeCurlGet();

    {
        const MCTrusting trusting(folder, MCTestTls::TestAuthorityPem);

        for (const std::string_view name : {"localhost", "127.0.0.1"})
        {
            const MCTest::Scope scope{std::string(name)};
            const MCTlsServer server({.Alpn = "http/1.1", .Answer = answer});
            const MCFetched trusted = Fetch(*transfer, SecureAddress(name, server));
            CHECK_EQ(trusted.Reason(), std::string());
            CHECK_EQ(trusted.Reply.Text, std::string(Said));
        }

        // Another name for this machine, which the certificate doesn't have.
        const MCTlsServer server({.Alpn = "http/1.1", .Answer = answer});
        const MCFetched misnamed = Fetch(*transfer, SecureAddress("other.localhost", server));
        CHECK(misnamed.Unreached(MCUnreached::Network));
        CHECK(misnamed.Reason().ends_with("(libcurl error 60)"));
        CHECK_EQ(misnamed.Reply.Statuses, 0);

        // Sent on from https to http: not followed.
        MCTestHost plain({{std::string(FileName), std::string(Said)}});
        const MCTlsServer sending({.Alpn = "http/1.1",
                                   .Answer = std::format("HTTP/1.1 302 Found\r\nLocation: {}\r\nContent-Length: 0\r\n"
                                                         "Connection: close\r\n\r\n",
                                                         FileAt(plain))});
        const MCFetched sent = Fetch(*transfer, SecureAddress("localhost", sending));
        REQUIRE(!sent.Done);
        CHECK(!sent.Done.error().Unreachable);
        CHECK_EQ(plain.Paths().size(), size_t{0});
    }

    {
        const MCTrusting trusting(folder, MCTestTls::OtherAuthorityPem);
        const MCTlsServer server({.Alpn = "http/1.1", .Answer = answer});
        const MCFetched untrusted = Fetch(*transfer, SecureAddress("localhost", server));
        CHECK(untrusted.Unreached(MCUnreached::Network));
        CHECK(untrusted.Reason().ends_with("(libcurl error 60)"));
        CHECK_EQ(untrusted.Reply.Statuses, 0);
    }

    struct MCDates
    {
        const char* From;
        const char* Until;
        bool Good;
    };

    for (const MCDates& dates :
         {MCDates{"20200101000000", "20990101000000", true}, MCDates{"20200101000000", "20210101000000", false},
          MCDates{"20980101000000", "20990101000000", false}})
    {
        const MCTest::Scope scope(std::format("{} to {}", dates.From, dates.Until));
        const std::string own = SelfSigned(dates.From, dates.Until);
        const MCTrusting trusting(folder, own);
        const MCTlsServer server({.Alpn = "http/1.1", .Answer = answer, .Certificate = own});
        const MCFetched fetched = Fetch(*transfer, SecureAddress("localhost", server));
        CHECK_EQ(fetched.Done.has_value(), dates.Good);

        if (!fetched.Done)
        {
            CHECK(!fetched.Done.error().Unreachable);
            CHECK(fetched.Reason().ends_with("(libcurl error 60)"));
        }
    }
}

TEST_CASE("curl: a proxy isn't to blame for a host that says nothing on the connection through it kept from before")
{
    const MCScratchFolder folder(TestGroup, "tunnel");
    const MCTrusting trusting(folder, MCTestTls::TestAuthorityPem);
    const MCTestTls::MCTlsServer server({.Alpn = "http/1.1",
                                         .Reads = false,
                                         .Proxy = true,
                                         .Answer = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}"});
    const MCVariable proxy(HttpsProxyVariable, std::format("http://127.0.0.1:{}", server.Port()));
    const MCVariable forAll(NoProxyVariable, NoHost);
    const auto transfer = MCMakeCurlGet(TunnelStep);
    const std::string address = SecureAddress(MCTestTls::ServerName, server);
    CHECK_EQ(Fetch(*transfer, address).Reason(), std::string());
    // (The server takes one connection: this is the same one.)
    const MCFetched silent = Fetch(*transfer, address);
    CHECK(silent.Reason().ends_with("(libcurl error 28)"));
    CHECK(silent.Unreached(MCUnreached::Network));
}

TEST_CASE("curl: the runner fails with the first option curl refuses, before it connects, and its next transfer is "
          "whole")
{
    MCTestHost host({{std::string(FileName), "file"}});
    MCCurlRunner runner;
    runner.Start(FileAt(host), "no such protocol");
    runner.Set<CURLOPT_MAXREDIRS>(-2);
    const MCCurlRunner::MCEnd refused = runner.Run(HttpStepTime);
    CHECK(refused.Code != CURLE_OK);
    CHECK(refused.Why.contains("PROTOCOLS_STR"));
    CHECK_EQ(host.Paths().size(), size_t{0});

    std::string body;
    runner.Start(FileAt(host), MCCurlRunner::Http);
    runner.Set<CURLOPT_WRITEDATA>(&body);
    runner.Set<CURLOPT_WRITEFUNCTION>(+[](char* data, size_t size, size_t count, void* user)
                                      {
                                          static_cast<std::string*>(user)->append(data, size * count);
                                          return size * count;
                                      });
    const MCCurlRunner::MCEnd end = runner.Run(HttpStepTime);
    CHECK_EQ(end.Why, std::string());
    CHECK(end.Code == CURLE_OK);
    CHECK_EQ(runner.Number(CURLINFO_RESPONSE_CODE), int64_t{HttpOk});
    CHECK_EQ(body, std::string("file"));
}

TEST_CASE("curl: the runner's wait ends at a wake from another thread, one before it included, or at its time")
{
    MCCurlRunner runner;
    const auto waited = [&runner](std::chrono::milliseconds most)
    {
        const auto start = std::chrono::steady_clock::now();
        CHECK(runner.Wait({}, most) == CURLM_OK);
        return std::chrono::steady_clock::now() - start;
    };

    constexpr auto Long = 60s;
    runner.Wake();
    CHECK(waited(Long) < EndsWithin);
    CHECK(waited(SilentStep) >= SilentStep);

    std::thread waker(
        [&runner]
        {
            std::this_thread::sleep_for(SilentStep);
            runner.Wake();
        });
    CHECK(waited(Long) < EndsWithin);
    waker.join();
}

#endif
