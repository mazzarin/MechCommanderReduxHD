// From Lukas-tek-no-logic's Linux build, pull request 7 (its MCHttpGetLinux.cpp). Built without the precompiled header,
// as the other platforms' transfers.
#include "MCHttpGetCurl.h"
#include "MCCurl.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <exception>
#include <format>
#include <ifaddrs.h>
#include <mbedtls/x509_crt.h>
#include <net/if.h>
#include <netinet/in.h>
#include <string>
#include <utility>

namespace
{
    constexpr std::string_view StoppedError = "stopped";
    constexpr std::string_view ContentRangeField = "content-range:";
    constexpr std::string_view StatusLine = "HTTP/";
    constexpr std::string_view Spaces = " \t\r\n";
    constexpr std::string_view SecureAddress = "https:";
    constexpr int64_t FirstFinal = 200;
    constexpr int64_t FirstRedirect = 300;
    constexpr int64_t FirstError = 400;

    /// <summary>
    /// curl's errors for a host out of reach, as the Mac's and Windows' lists: a name not found, a connection refused,
    /// lost or timed out, an answer that isn't HTTP, and the secure connection refused, as when something between scans
    /// https with its own certificate or blocks it.
    /// </summary>
    constexpr std::array UnreachableErrors = {
        CURLE_COULDNT_RESOLVE_PROXY, CURLE_COULDNT_RESOLVE_HOST, CURLE_COULDNT_CONNECT,
        CURLE_OPERATION_TIMEDOUT,    CURLE_SSL_CONNECT_ERROR,    CURLE_PEER_FAILED_VERIFICATION,
        CURLE_GOT_NOTHING,           CURLE_SEND_ERROR,           CURLE_RECV_ERROR,
        CURLE_PARTIAL_FILE,          CURLE_WEIRD_SERVER_REPLY,   CURLE_PROXY,
    };

    /// <summary>
    /// Whether a certificate was refused, as <paramref name="why"/> says it, for being out of date or not yet valid. curl
    /// gives no number for it with Mbed TLS, only Mbed TLS's words, asked of it here.
    /// </summary>
    bool RefusedForItsDate(std::string_view why)
    {
        constexpr std::array<uint32_t, 2> Dates = {MBEDTLS_X509_BADCERT_EXPIRED, MBEDTLS_X509_BADCERT_FUTURE};
        constexpr size_t MostText = 256;
        return std::ranges::any_of(Dates,
                                   [why](uint32_t date)
                                   {
                                       std::array<char, MostText> text{};

                                       if (mbedtls_x509_crt_verify_info(text.data(), text.size(), "", date) <= 0)
                                       {
                                           return false;
                                       }

                                       std::string_view words = text.data();
                                       words = words.substr(0, words.find('\n'));
                                       return why.contains(words);
                                   });
    }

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

    /// <summary>An answer as curl hands it over, passed on to the reply: its status once its headers end.</summary>
    struct MCAnswer
    {
        const MCCurlRunner& Runner;
        MCHttpSource::MCReply& Reply;
        /// <summary>Redirects are followed, so one's own answer isn't the reply's.</summary>
        bool Follows = false;
        std::string ContentRange;
        /// <summary>An answer began, a redirect's included: whatever is between here and the host answered too.</summary>
        bool Began = false;
        bool StatusTold = false;
        /// <summary>The reply asked for no more.</summary>
        bool Stopped = false;
        /// <summary>What the reply threw: kept until curl, which is C, has returned.</summary>
        std::exception_ptr Thrown;

        /// <returns>Whether the reply wants more.</returns>
        bool TellStatus()
        {
            if (!std::exchange(StatusTold, true))
            {
                Stopped = !Reply.Status(static_cast<int>(Runner.Number(CURLINFO_RESPONSE_CODE)), ContentRange);
            }

            return !Stopped;
        }

        /// <summary>One line of an answer's head.</summary>
        /// <returns>Whether to go on.</returns>
        bool TakeLine(std::string_view line)
        {
            line = line.substr(0, line.find_last_not_of(Spaces) + 1);

            if (line.starts_with(StatusLine))
            {
                // An answer of its own: a redirect's or an interim one's headers aren't the next's.
                ContentRange.clear();
                Began = true;
            }
            else if (line.empty())
            {
                const int64_t status = Runner.Number(CURLINFO_RESPONSE_CODE);
                const bool passing = status < FirstFinal || (Follows && status >= FirstRedirect && status < FirstError);
                // (A redirect that goes nowhere is told with its body, or as the answer ends.)
                return passing || TellStatus();
            }
            else if (line.size() > ContentRangeField.size() &&
                     std::ranges::equal(line.substr(0, ContentRangeField.size()), ContentRangeField, {}, [](char letter)
                                        { return letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter; }))
            {
                line.remove_prefix(ContentRangeField.size());
                line.remove_prefix(std::min(line.find_first_not_of(Spaces), line.size()));
                ContentRange = line;
            }

            return true;
        }

        /// <summary>The body's next piece.</summary>
        /// <returns>Whether to go on.</returns>
        bool TakeBody(std::string_view piece)
        {
            Stopped = !TellStatus() || !Reply.Body(piece);
            return !Stopped;
        }
    };

    /// <summary>curl's callback for an answer's lines or its body, each a call of <paramref name="Take"/>.</summary>
    template <bool (MCAnswer::*Take)(std::string_view)>
    size_t OnBytes(char* data, size_t size, size_t count, void* user)
    {
        MCAnswer& answer = *static_cast<MCAnswer*>(user);
        const size_t bytes = size * count;

        try
        {
            return (answer.*Take)({data, bytes}) ? bytes : CURL_WRITEFUNC_ERROR;
        }
        catch (...)
        {
            answer.Thrown = std::current_exception();
            return CURL_WRITEFUNC_ERROR;
        }
    }

    class MCCurlGet final : public MCHttpSource::MCGet
    {
    public:
        explicit MCCurlGet(std::chrono::milliseconds step) : _Step(step) {}

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t from,
                                                          MCHttpSource::MCReply& reply) override
        {
            Begin(url);

            if (from != 0)
            {
                _Runner.Set<CURLOPT_RANGE>(std::format("{}-", from).c_str());
            }

            return Send(url, true, reply);
        }

        std::expected<void, MCHttpSource::MCGetError> Post(const std::string& url, const MCHttpSource::MCPost& post,
                                                           MCHttpSource::MCReply& reply) override
        {
            Begin(url);
            _Runner.Header(std::format("Content-Type: {}", post.ContentType));
            _Runner.Header("Accept: application/json");
            // None waited for: the body goes with the headers.
            _Runner.Header("Expect:");
            _Runner.Set<CURLOPT_POST>(true);
            // On a connection of its own: when one kept from before ends with no answer, curl sends the request again,
            // and the host may have done what the first asked (made an account, which the second is then refused). A
            // poll, every second or so, has no such answer to lose, and goes on the one kept.
            _Runner.Set<CURLOPT_FRESH_CONNECT>(!post.Repeatable);
            _Runner.Set<CURLOPT_POSTFIELDSIZE_LARGE>(post.Body.size());
            _Runner.Set<CURLOPT_POSTFIELDS>(post.Body.data());

            if (!post.UserAgent.empty())
            {
                _Runner.Set<CURLOPT_USERAGENT>(post.UserAgent.c_str());
            }

            // A redirect is its answer: what it posts goes only to the address asked (MCGet::Post).
            return Send(url, false, reply);
        }

        void Cancel() override { _Runner.Cancel(); }

    private:
        /// <summary>
        /// A request's own headers: the bytes as stored (a compressed answer's ranges would count the compressed bytes),
        /// and the host's latest, never a cache's between.
        /// </summary>
        void Begin(const std::string& url)
        {
            _Runner.Start(url, MCCurlRunner::Http);
            _Runner.Header("Accept-Encoding: identity");
            _Runner.Header("Cache-Control: no-cache");
        }

        std::expected<void, MCHttpSource::MCGetError> Send(const std::string& url, bool follows,
                                                           MCHttpSource::MCReply& reply)
        {
            MCAnswer answer{.Runner = _Runner, .Reply = reply, .Follows = follows};
            _Runner.Set<CURLOPT_FOLLOWLOCATION>(follows);
            _Runner.Set<CURLOPT_SUPPRESS_CONNECT_HEADERS>(true);
            _Runner.Set<CURLOPT_HEADERFUNCTION>(&OnBytes<&MCAnswer::TakeLine>);
            _Runner.Set<CURLOPT_HEADERDATA>(&answer);
            _Runner.Set<CURLOPT_WRITEFUNCTION>(&OnBytes<&MCAnswer::TakeBody>);
            _Runner.Set<CURLOPT_WRITEDATA>(&answer);
            const MCCurlRunner::MCEnd end = _Runner.Run(_Step);
            // Off the transfer before what its options point at goes, however this ends.
            _Runner.Leave();

            if (answer.Thrown)
            {
                std::rethrow_exception(answer.Thrown);
            }

            return Outcome(end, answer, url);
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

            return std::unexpected(Unreached(end, answer.Began, url));
        }

        /// <summary>
        /// What curl's error says of <paramref name="url"/>: whether the host was out of reach, and why. A proxy that had
        /// <paramref name="began"/> to pass on an answer isn't to blame, as on Windows, nor one that had made the way
        /// through to the host.
        /// </summary>
        MCHttpSource::MCGetError Unreached(const MCCurlRunner::MCEnd& end, bool began, std::string_view url) const
        {
            // A certificate out of date or not yet valid: a computer's clock wrong is likelier than a firewall.
            const bool clock = end.Code == CURLE_PEER_FAILED_VERIFICATION && RefusedForItsDate(end.Why);
            // An answer that isn't HTTP: curl takes it for HTTP's first version, which it refuses with the error of an
            // address it doesn't speak. But it had connected (the port is -1 before), and got no status (as a redirect
            // to such an address has).
            const bool garbled = end.Code == CURLE_UNSUPPORTED_PROTOCOL && _Runner.Number(CURLINFO_PRIMARY_PORT) > 0 &&
                                 _Runner.Number(CURLINFO_RESPONSE_CODE) == 0;
            MCHttpSource::MCGetError error{
                .Unreachable = garbled || (std::ranges::contains(UnreachableErrors, end.Code) && !clock),
                .Reason = std::format("{} (libcurl error {})", end.Why, static_cast<int>(end.Code))};

            if (!error.Unreachable)
            {
                return error;
            }

            const int64_t system = _Runner.Number(CURLINFO_OS_ERRNO);
            const bool connecting = end.Code == CURLE_COULDNT_CONNECT || end.Code == CURLE_OPERATION_TIMEDOUT;
            const int64_t tunnel = _Runner.Number(CURLINFO_HTTP_CONNECTCODE);
            // The code is there only as the way is made, by a proxy that speaks HTTP. A secure request goes to the host
            // itself, so one sent shows a way made for an earlier one, or by another kind of proxy.
            const bool through = (tunnel >= FirstFinal && tunnel < FirstRedirect) ||
                                 (url.starts_with(SecureAddress) && _Runner.Number(CURLINFO_REQUEST_SIZE) > 0);
            const bool passedOn = began || through;

            // Offline first, as on Windows: with no network nothing answers, a proxy or a firewall no more than the host.
            if (!OnNetwork())
            {
                error.Why = MCHttpSource::MCUnreached::Offline;
            }
            else if (end.Code == CURLE_COULDNT_RESOLVE_PROXY || end.Code == CURLE_PROXY ||
                     (connecting && !passedOn && _Runner.Number(CURLINFO_USED_PROXY) != 0))
            {
                error.Why = MCHttpSource::MCUnreached::Proxy;
            }
            else if (end.Code == CURLE_COULDNT_CONNECT && (system == EPERM || system == EACCES))
            {
                // This computer's own firewall answers so; a refusal from beyond it is ECONNREFUSED.
                error.Why = MCHttpSource::MCUnreached::Refused;
            }

            return error;
        }

        std::chrono::milliseconds _Step;
        MCCurlRunner _Runner;
    };
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeCurlGet(std::chrono::milliseconds step)
{
    return std::make_unique<MCCurlGet>(step);
}

#ifdef __linux__
std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGet()
{
    return MCMakeCurlGet();
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGetWaiting(std::chrono::milliseconds step)
{
    return MCMakeCurlGet(step);
}
#endif
