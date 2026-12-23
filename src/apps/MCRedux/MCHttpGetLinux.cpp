// Built without the precompiled header, as the other platforms' transfers.
#include "MCCurl.h"
#include "MCHttpGet.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <format>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <string>
#include <utility>

namespace
{
    constexpr std::string_view StoppedError = "stopped";
    constexpr std::string_view ContentRangeField = "content-range:";
    constexpr std::string_view StatusLine = "HTTP/";
    constexpr long FirstFinal = 200;
    constexpr long FirstRedirect = 300;
    constexpr long FirstError = 400;
    /// <summary>OpenSSL's results for a certificate not yet valid and one out of date (CURLINFO_SSL_VERIFYRESULT).</summary>
    constexpr std::array<long, 2> DateRefusals = {9, 10};

    /// <summary>
    /// libcurl's errors for a host out of reach, as the Mac's and Windows' lists: a name not found, a connection refused,
    /// lost or timed out, an answer that isn't HTTP, and the secure connection refused, as when something between scans
    /// https with its own certificate or blocks it.
    /// </summary>
    constexpr std::array UnreachableErrors = {
        CURLE_COULDNT_RESOLVE_PROXY,
        CURLE_COULDNT_RESOLVE_HOST,
        CURLE_COULDNT_CONNECT,
        CURLE_OPERATION_TIMEDOUT,
        CURLE_SSL_CONNECT_ERROR,
        CURLE_PEER_FAILED_VERIFICATION,
        CURLE_GOT_NOTHING,
        CURLE_SEND_ERROR,
        CURLE_RECV_ERROR,
        CURLE_PARTIAL_FILE,
        CURLE_HTTP2,
        CURLE_HTTP2_STREAM,
        CURLE_WEIRD_SERVER_REPLY,
        CURLE_PROXY,
    };

    /// <summary>Whether this computer has an address on a network that's up, besides its own loopback's.</summary>
    bool OnNetwork()
    {
        ifaddrs* all = nullptr;

        if (getifaddrs(&all) != 0)
        {
            // It can't say: the network's fault, not taken for offline.
            return true;
        }

        bool found = false;

        for (const ifaddrs* at = all; at != nullptr && !found; at = at->ifa_next)
        {
            if (at->ifa_addr == nullptr || (at->ifa_flags & IFF_LOOPBACK) != 0 || (at->ifa_flags & IFF_RUNNING) == 0)
            {
                continue;
            }

            if (at->ifa_addr->sa_family == AF_INET6)
            {
                // A link's own address is there without a network's.
                found = !IN6_IS_ADDR_LINKLOCAL(&reinterpret_cast<const sockaddr_in6*>(at->ifa_addr)->sin6_addr);
            }
            else
            {
                found = at->ifa_addr->sa_family == AF_INET;
            }
        }

        freeifaddrs(all);
        return found;
    }

    /// <summary>A transfer's failure that isn't the host out of reach.</summary>
    MCHttpSource::MCGetError Failed(std::string reason)
    {
        return {.Unreachable = false, .Reason = std::move(reason)};
    }

    /// <summary>An answer as libcurl hands it over, passed on to the reply: its status once its headers end.</summary>
    struct MCAnswer
    {
        const MCCurl& Curl;
        CURL* Easy;
        MCHttpSource::MCReply& Reply;
        /// <summary>Redirects are followed, so one's own answer isn't the reply's.</summary>
        bool Follows = false;
        std::string ContentRange;
        bool StatusTold = false;
        /// <summary>The reply asked for no more.</summary>
        bool Stopped = false;

        bool TellStatus()
        {
            if (!StatusTold)
            {
                StatusTold = true;
                long status = 0;
                Curl.EasyGetinfo(Easy, CURLINFO_RESPONSE_CODE, &status);
                Stopped = !Reply.Status(static_cast<int>(status), ContentRange);
            }

            return !Stopped;
        }
    };

    size_t TakeHeader(char* data, size_t size, size_t count, void* user)
    {
        MCAnswer& answer = *static_cast<MCAnswer*>(user);
        const size_t bytes = size * count;
        std::string_view line(data, bytes);

        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0)
        {
            line.remove_suffix(1);
        }

        if (line.starts_with(StatusLine))
        {
            // An answer of its own: a redirect's or an interim one's headers aren't the next's.
            answer.ContentRange.clear();
        }
        else if (line.empty())
        {
            long status = 0;
            answer.Curl.EasyGetinfo(answer.Easy, CURLINFO_RESPONSE_CODE, &status);
            const bool passing =
                status < FirstFinal || (answer.Follows && status >= FirstRedirect && status < FirstError);

            // (A redirect that goes nowhere is told with its body, or as the answer ends.)
            if (!passing && !answer.TellStatus())
            {
                return CURL_WRITEFUNC_ERROR;
            }
        }
        else if (line.size() > ContentRangeField.size() &&
                 std::ranges::equal(line.substr(0, ContentRangeField.size()), ContentRangeField, {}, [](char letter)
                                    { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); }))
        {
            line.remove_prefix(ContentRangeField.size());
            line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
            answer.ContentRange = line;
        }

        return bytes;
    }

    size_t TakeBody(char* data, size_t size, size_t count, void* user)
    {
        MCAnswer& answer = *static_cast<MCAnswer*>(user);
        const size_t bytes = size * count;

        if (!answer.TellStatus())
        {
            return CURL_WRITEFUNC_ERROR;
        }

        answer.Stopped = !answer.Reply.Body({data, bytes});
        return answer.Stopped ? CURL_WRITEFUNC_ERROR : bytes;
    }

    class MCLinuxGet final : public MCHttpSource::MCGet
    {
    public:
        MCLinuxGet(const MCCurl& curl, std::chrono::milliseconds step) : _Curl(curl), _Step(step), _Runner(curl) {}

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t from,
                                                          MCHttpSource::MCReply& reply) override
        {
            return Send(url, from, nullptr, reply);
        }

        std::expected<void, MCHttpSource::MCGetError> Post(const std::string& url, const MCHttpSource::MCPost& post,
                                                           MCHttpSource::MCReply& reply) override
        {
            return Send(url, 0, &post, reply);
        }

        void Cancel() override { _Runner.Cancel(); }

    private:
        std::expected<void, MCHttpSource::MCGetError> Send(const std::string& url, uint64_t from,
                                                           const MCHttpSource::MCPost* post,
                                                           MCHttpSource::MCReply& reply)
        {
            if (!_Runner.Made())
            {
                return std::unexpected(Failed("libcurl gave no transfer"));
            }

            _Runner.Fresh(url);
            CURL* const easy = _Runner.Handle();
            MCCurlHeaders headers(_Curl);
            // The bytes as stored: a compressed answer's ranges would count the compressed bytes. The host's latest,
            // never a cache's between.
            headers.Add("Accept-Encoding: identity");
            headers.Add("Cache-Control: no-cache");

            if (from != 0)
            {
                _Curl.EasySetopt(easy, CURLOPT_RANGE, std::format("{}-", from).c_str());
            }

            if (post != nullptr)
            {
                headers.Add(std::format("Content-Type: {}", post->ContentType));
                headers.Add("Accept: application/json");
                // None waited for: the body goes with the headers.
                headers.Add("Expect:");
                _Curl.EasySetopt(easy, CURLOPT_POST, 1L);
                _Curl.EasySetopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(post->Body.size()));
                _Curl.EasySetopt(easy, CURLOPT_POSTFIELDS, post->Body.data());

                if (!post->UserAgent.empty())
                {
                    _Curl.EasySetopt(easy, CURLOPT_USERAGENT, post->UserAgent.c_str());
                }
            }

            // A POST's redirect is its answer: what it posts goes only to the address asked (MCGet::Post).
            MCAnswer answer{.Curl = _Curl, .Easy = easy, .Reply = reply, .Follows = post == nullptr};
            _Curl.EasySetopt(easy, CURLOPT_FOLLOWLOCATION, answer.Follows ? 1L : 0L);
            _Curl.EasySetopt(easy, CURLOPT_HTTPHEADER, headers.List());
            _Curl.EasySetopt(easy, CURLOPT_SUPPRESS_CONNECT_HEADERS, 1L);
            _Curl.EasySetopt(easy, CURLOPT_HEADERFUNCTION, &TakeHeader);
            _Curl.EasySetopt(easy, CURLOPT_HEADERDATA, &answer);
            _Curl.EasySetopt(easy, CURLOPT_WRITEFUNCTION, &TakeBody);
            _Curl.EasySetopt(easy, CURLOPT_WRITEDATA, &answer);
            const MCCurlRunner::MCEnd end = _Runner.Run(_Step);
            // Off the transfer before what its options point at goes.
            const auto done = Outcome(end, answer, url);
            _Runner.Leave();
            return done;
        }

        std::expected<void, MCHttpSource::MCGetError> Outcome(const MCCurlRunner::MCEnd& end, MCAnswer& answer,
                                                              const std::string& url) const
        {
            if (end.Cancelled || _Runner.Cancelled())
            {
                return std::unexpected(Failed(std::string(StoppedError)));
            }

            if (answer.Stopped)
            {
                return {};
            }

            if (end.Code == CURLE_OK)
            {
                // An answer with no body, or a redirect that names nowhere.
                answer.TellStatus();
                return {};
            }

            if (end.Code == CURLE_URL_MALFORMAT)
            {
                return std::unexpected(Failed(std::format("\"{}\" isn't an address", url)));
            }

            return std::unexpected(Unreached(end.Code));
        }

        /// <summary>What libcurl's error says: whether the host was out of reach, and why.</summary>
        MCHttpSource::MCGetError Unreached(CURLcode code) const
        {
            CURL* const easy = _Runner.Handle();
            MCHttpSource::MCGetError error{
                .Unreachable = std::ranges::contains(UnreachableErrors, code),
                .Reason = std::format("{} (libcurl error {})", _Curl.EasyStrerror(code), static_cast<int>(code))};
            long refusal = 0;
            _Curl.EasyGetinfo(easy, CURLINFO_SSL_VERIFYRESULT, &refusal);

            // A certificate out of date or not yet valid: a computer's clock wrong is likelier than a firewall.
            if (code == CURLE_PEER_FAILED_VERIFICATION && std::ranges::contains(DateRefusals, refusal))
            {
                error.Unreachable = false;
            }

            if (!error.Unreachable)
            {
                return error;
            }

            long system = 0;
            _Curl.EasyGetinfo(easy, CURLINFO_OS_ERRNO, &system);

            if (code == CURLE_COULDNT_RESOLVE_PROXY || code == CURLE_PROXY ||
                (code == CURLE_COULDNT_CONNECT && Proxied()))
            {
                error.Why = MCHttpSource::MCUnreached::Proxy;
            }
            else if (code == CURLE_COULDNT_CONNECT && (system == EPERM || system == EACCES))
            {
                // This computer's own firewall answers so; a refusal from beyond it is ECONNREFUSED.
                error.Why = MCHttpSource::MCUnreached::Refused;
            }
            else if (!OnNetwork())
            {
                error.Why = MCHttpSource::MCUnreached::Offline;
            }

            return error;
        }

        /// <summary>Whether the transfer went by a proxy, where libcurl says (from 8.7).</summary>
        bool Proxied() const
        {
            long proxied = 0;
#if LIBCURL_VERSION_NUM >= 0x080700
            _Curl.EasyGetinfo(_Runner.Handle(), CURLINFO_USED_PROXY, &proxied);
#endif
            return proxied != 0;
        }

        const MCCurl& _Curl;
        std::chrono::milliseconds _Step;
        MCCurlRunner _Runner;
    };

    /// <summary>The transfer of a system without libcurl: each fails, saying so.</summary>
    class MCNoGet final : public MCHttpSource::MCGet
    {
    public:
        std::expected<void, MCHttpSource::MCGetError> Get(const std::string&, uint64_t, MCHttpSource::MCReply&) override
        {
            return std::unexpected(Failed(MCCurl::Missing));
        }
    };
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGet()
{
    return MCMakeHttpGetWaiting(HttpStepTime);
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGetWaiting(std::chrono::milliseconds step)
{
    if (const MCCurl* const curl = MCCurl::Get(); curl != nullptr)
    {
        return std::make_unique<MCLinuxGet>(*curl, step);
    }

    return std::make_unique<MCNoGet>();
}
