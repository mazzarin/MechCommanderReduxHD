// Built without the precompiled header: Windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCHttpGet.h"

#ifdef _WIN32

#include "MCWinHttp.h"

// The shared installer, which builds this file too, keeps no log (MCInstaller.vcxproj).
#ifndef MC_SHARED_INSTALLER
#include "MCWinHttpRefusal.h"
#endif

#include <objbase.h>
#include <netlistmgr.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "ws2_32.lib")

#include <algorithm>
#include <array>
#include <condition_variable>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace
{
    /// <summary>The body is read in pieces this big.</summary>
    constexpr size_t PieceBytes = 64 * 1024;
    constexpr std::string_view StoppedError = "stopped";
    constexpr const wchar_t* GetVerb = L"GET";
    constexpr const wchar_t* PostVerb = L"POST";
    constexpr std::wstring_view JsonType = L"application/json";
    /// <summary>
    /// The notices a request's callback gets: each step's end, its handle's closing (its last), and why a secure
    /// connection was refused (before the step's error).
    /// </summary>
    constexpr DWORD CallbackNotices =
        WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE;

    /// <summary>
    /// WinHTTP's errors for a host out of reach: a timeout (12002), its name not found (12007), no connection (12029), a
    /// connection reset or ended (12030), ended before any answer (12152); and the secure connection refused, as when
    /// something between scans https with its own certificate (an antivirus) or blocks it: no secure channel (12175,
    /// 12157), a certificate not trusted or for another name (12045, 12038, 12169). A certificate out of date (12037) is
    /// left out: a computer's clock wrong is likelier than a firewall.
    /// </summary>
    constexpr std::array<DWORD, 10> UnreachableErrors = {ERROR_WINHTTP_TIMEOUT,
                                                         ERROR_WINHTTP_NAME_NOT_RESOLVED,
                                                         ERROR_WINHTTP_CANNOT_CONNECT,
                                                         ERROR_WINHTTP_CONNECTION_ERROR,
                                                         ERROR_WINHTTP_INVALID_SERVER_RESPONSE,
                                                         ERROR_WINHTTP_SECURE_FAILURE,
                                                         ERROR_WINHTTP_SECURE_CHANNEL_ERROR,
                                                         ERROR_WINHTTP_SECURE_INVALID_CA,
                                                         ERROR_WINHTTP_SECURE_CERT_CN_INVALID,
                                                         ERROR_WINHTTP_SECURE_INVALID_CERT};

    /// <summary>The network connections that carry traffic, and those that reach the internet, Windows' own view.</summary>
    constexpr NLM_CONNECTIVITY Connected = static_cast<NLM_CONNECTIVITY>(
        NLM_CONNECTIVITY_IPV4_SUBNET | NLM_CONNECTIVITY_IPV4_LOCALNETWORK | NLM_CONNECTIVITY_IPV4_INTERNET |
        NLM_CONNECTIVITY_IPV6_SUBNET | NLM_CONNECTIVITY_IPV6_LOCALNETWORK | NLM_CONNECTIVITY_IPV6_INTERNET);
    constexpr NLM_CONNECTIVITY OnInternet =
        static_cast<NLM_CONNECTIVITY>(NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET);

    /// <summary>How far this computer's network reaches, as Windows' Network List Manager says.</summary>
    enum class MCOnline : uint8_t
    {
        /// <summary>Windows can't say.</summary>
        Unknown,
        None,
        /// <summary>A network, but not the internet (as Windows checks it, which a strict network can fool).</summary>
        Local,
        Internet,
    };

    /// <summary>How far this computer's network reaches, Windows says.</summary>
    MCOnline Online()
    {
        // This thread's COM, if it has none yet (a thread with its own keeps it).
        const HRESULT started = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

        if (FAILED(started) && started != RPC_E_CHANGED_MODE)
        {
            return MCOnline::Unknown;
        }

        MCOnline online = MCOnline::Unknown;
        INetworkListManager* manager = nullptr;

        if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&manager))))
        {
            NLM_CONNECTIVITY connectivity = NLM_CONNECTIVITY_DISCONNECTED;

            if (SUCCEEDED(manager->GetConnectivity(&connectivity)))
            {
                online = (connectivity & OnInternet) != 0  ? MCOnline::Internet
                         : (connectivity & Connected) != 0 ? MCOnline::Local
                                                           : MCOnline::None;
            }

            manager->Release();
        }

        if (SUCCEEDED(started))
        {
            CoUninitialize();
        }

        return online;
    }

    /// <summary>Whether a proxy is set for this Windows account (Settings' manual proxy), which WinHTTP goes through.</summary>
    bool ProxySet()
    {
        WINHTTP_CURRENT_USER_IE_PROXY_CONFIG config{};

        if (!WinHttpGetIEProxyConfigForCurrentUser(&config))
        {
            return false;
        }

        const bool set = config.lpszProxy != nullptr && config.lpszProxy[0] != L'\0';

        for (const LPWSTR text : {config.lpszAutoConfigUrl, config.lpszProxy, config.lpszProxyBypass})
        {
            if (text != nullptr)
            {
                GlobalFree(text);
            }
        }

        return set;
    }

    /// <summary>
    /// Why WinHTTP's <paramref name="error"/> (one of <see cref="UnreachableErrors"/>) left the host out of reach: no
    /// network is offline; with a proxy set, a connection failing is the proxy's; the name not found is offline, unless
    /// Windows says it's on the internet (a filter's, then); a connection refused may be a firewall's here (Refused,
    /// which the request checks: <see cref="BlockedHere"/>); anything else, no answer.
    /// </summary>
    MCHttpSource::MCUnreached UnreachedBy(DWORD error)
    {
        using enum MCHttpSource::MCUnreached;
        const bool connecting = error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_TIMEOUT ||
                                error == ERROR_WINHTTP_NAME_NOT_RESOLVED;
        const MCOnline online = Online();

        if (online == MCOnline::None)
        {
            return Offline;
        }

        if (connecting && ProxySet())
        {
            return Proxy;
        }

        if (error == ERROR_WINHTTP_NAME_NOT_RESOLVED)
        {
            return online == MCOnline::Internet ? Network : Offline;
        }

        return error == ERROR_WINHTTP_CANNOT_CONNECT ? Refused : Network;
    }

    /// <summary>How long the check of a connection refused waits for an address's answer.</summary>
    constexpr timeval ProbeWait{.tv_sec = 1, .tv_usec = 0};

    /// <summary>
    /// What one of the host's addresses answers this program's connection: refused on this computer (true: a firewall's
    /// rule, which Windows Filtering Platform answers with WSAEACCES), made or refused from far off (false), or nothing
    /// that says (no route, no answer within <see cref="ProbeWait"/>).
    /// </summary>
    std::optional<bool> RefusedHere(const ADDRINFOW& address)
    {
        const SOCKET probe = socket(address.ai_family, address.ai_socktype, address.ai_protocol);

        if (probe == INVALID_SOCKET)
        {
            return std::nullopt;
        }

        std::optional<bool> refused;
        u_long nonBlocking = 1;

        if (ioctlsocket(probe, FIONBIO, &nonBlocking) == 0)
        {
            int error =
                connect(probe, address.ai_addr, static_cast<int>(address.ai_addrlen)) == 0 ? 0 : WSAGetLastError();

            // Under way: its end, when it comes in time.
            if (error == WSAEWOULDBLOCK)
            {
                fd_set made;
                fd_set failed;
                FD_ZERO(&made);
                FD_ZERO(&failed);
                FD_SET(probe, &made);
                FD_SET(probe, &failed);
                int size = sizeof(error);
                // Some SDKs' select takes the wait as not const.
                timeval wait = ProbeWait;

                if (select(0, nullptr, &made, &failed, &wait) <= 0 ||
                    getsockopt(probe, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) != 0)
                {
                    error = WSAETIMEDOUT;
                }
            }

            if (error == WSAEACCES)
            {
                refused = true;
            }
            else if (error == 0 || error == WSAECONNREFUSED)
            {
                refused = false;
            }
        }

        closesocket(probe);
        return refused;
    }

    /// <summary>
    /// Whether this program's connections to <paramref name="host"/> are refused on this computer, before they leave
    /// it: a firewall's rule. Each of its addresses asked, in any order: refused here by one and let out by none (one
    /// let out, or <paramref name="stopped"/>: false).
    /// </summary>
    bool BlockedHere(const std::wstring& host, INTERNET_PORT port, const std::function<bool()>& stopped)
    {
        WSADATA data{};

        if (stopped() || WSAStartup(MAKEWORD(2, 2), &data) != 0)
        {
            return false;
        }

        ADDRINFOW hints{};
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        ADDRINFOW* found = nullptr;
        bool blocked = false;

        if (GetAddrInfoW(host.c_str(), std::to_wstring(port).c_str(), &hints, &found) == 0)
        {
            for (const ADDRINFOW* at = found; at != nullptr; at = at->ai_next)
            {
                const std::optional<bool> refused = stopped() ? std::optional(false) : RefusedHere(*at);

                // A connection let out (or a stop): not a block here, whatever another address said.
                if (refused.has_value() && !*refused)
                {
                    blocked = false;
                    break;
                }

                blocked = blocked || refused.value_or(false);
            }

            FreeAddrInfoW(found);
        }

        WSACleanup();
        return blocked;
    }

    /// <summary>What failed, with WinHTTP's error, and whether that's the host out of reach, and why.</summary>
    MCHttpSource::MCGetError Failed(std::string_view what, DWORD error)
    {
        const bool unreachable = std::ranges::find(UnreachableErrors, error) != UnreachableErrors.end();
        return {.Unreachable = unreachable,
                .Reason = std::format("{} failed (WinHTTP error {})", what, error),
                .Why = unreachable ? UnreachedBy(error) : MCHttpSource::MCUnreached::Network};
    }

    /// <summary>A failure that isn't WinHTTP's: never the host out of reach.</summary>
    MCHttpSource::MCGetError Failed(std::string reason)
    {
        return {.Unreachable = false, .Reason = std::move(reason)};
    }

    /// <summary>The answer's Content-Range header, or empty (it's ASCII, so each wide character narrows as is).</summary>
    std::string ContentRange(HINTERNET request)
    {
        DWORD size = 0;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX,
                            WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);

        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0)
        {
            return {};
        }

        std::wstring header(size / sizeof(wchar_t), L'\0');

        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, header.data(),
                                 &size, WINHTTP_NO_HEADER_INDEX))
        {
            return {};
        }

        header.resize(size / sizeof(wchar_t));
        std::string narrow;

        for (const wchar_t c : header)
        {
            narrow += c < 0x80 ? static_cast<char>(c) : '?';
        }

        return narrow;
    }

    /// <summary>
    /// A request's steps as WinHTTP's callback reports them (it's asynchronous inside, so a cancel can close it while
    /// a step is under way): each step's end, what it brought, and the handle's closing, after which no callback
    /// comes. The callback notifies under the lock, so the thread waiting never ends the state while it's in use.
    /// </summary>
    struct MCRequestState
    {
        std::mutex Lock;
        std::condition_variable Changed;
        bool Done = false;
        DWORD Error = 0;
        DWORD Bytes = 0;
        bool Closed = false;
        /// <summary>Why the step's secure connection was refused (WINHTTP_CALLBACK_STATUS_SECURE_FAILURE's flags).</summary>
        DWORD SecureFlags = 0;
        /// <summary>The request's host, for the log of a secure connection refused.</summary>
        std::wstring Host;
    };

    void CALLBACK OnStatus(HINTERNET, DWORD_PTR context, DWORD notice, LPVOID information, DWORD length)
    {
        // The connection's and session's handles carry none: only a request's steps are followed.
        if (context == 0)
        {
            return;
        }

        auto& state = *reinterpret_cast<MCRequestState*>(context);
        const std::scoped_lock lock(state.Lock);

        switch (notice)
        {
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
                state.Done = true;
                break;
            case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE:
            {
                state.Done = true;
                state.Bytes = *static_cast<const DWORD*>(information);
                break;
            }
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            {
                state.Done = true;
                state.Bytes = length;
                break;
            }
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
            {
                state.Done = true;
                state.Error = static_cast<const WINHTTP_ASYNC_RESULT*>(information)->dwError;
                break;
            }
            case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
                state.Closed = true;
                break;
            case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE:
            {
                // The step's error follows, which ends it.
                state.SecureFlags = *static_cast<const DWORD*>(information);
                return;
            }
            default:
                return;
        }

        state.Changed.notify_all();
    }

    class MCWinGet final : public MCHttpSource::MCGet
    {
    public:
        explicit MCWinGet(std::chrono::milliseconds step)
            : _Session(MCWinHttp::OpenSession(static_cast<int>(step.count()), WINHTTP_FLAG_ASYNC))
        {
            if (_Session == nullptr)
            {
                _OpenError = GetLastError();
            }
        }

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t from,
                                                          MCHttpSource::MCReply& reply) override
        {
            const std::wstring range = from != 0 ? std::format(L"Range: bytes={}-", from) : std::wstring();
            return Send({.Url = url, .Headers = range}, reply);
        }

        std::expected<void, MCHttpSource::MCGetError> Post(const std::string& url, const MCHttpSource::MCPost& post,
                                                           MCHttpSource::MCReply& reply) override
        {
            std::wstring headers =
                std::format(L"Content-Type: {}\r\nAccept: {}\r\n", MCWinHttp::Wide(post.ContentType), JsonType);

            // A request's own header takes the place of the session's.
            if (!post.UserAgent.empty())
            {
                headers += std::format(L"User-Agent: {}\r\n", MCWinHttp::Wide(post.UserAgent));
            }

            return Send({.Url = url, .Headers = headers, .Body = post.Body, .Post = true}, reply);
        }

        /// <summary>
        /// From any thread: closes the request under way, which WinHTTP allows while its step is pending (never while
        /// another thread is in a call on it: those are made under the same lock), so that step ends at once.
        /// </summary>
        void Cancel() override
        {
            const std::scoped_lock lock(_Lock);
            _Cancelled = true;

            if (_Request != nullptr)
            {
                WinHttpCloseHandle(_Request);
                _Request = nullptr;
            }
        }

    private:
        /// <summary>A request to send: its address, extra headers (each ending "\r\n", or none), body and verb.</summary>
        struct MCSend
        {
            const std::string& Url;
            std::wstring Headers;
            std::string_view Body;
            /// <summary>A POST (else a GET).</summary>
            bool Post = false;
        };

        /// <summary>Sends <paramref name="send"/> and passes its answer to <paramref name="reply"/>.</summary>
        std::expected<void, MCHttpSource::MCGetError> Send(const MCSend& send, MCHttpSource::MCReply& reply)
        {
            const std::string& url = send.Url;

            if (_Session == nullptr)
            {
                return std::unexpected(Failed("Opening WinHTTP", _OpenError));
            }

            const std::wstring address = MCWinHttp::Wide(url);
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwHostNameLength = static_cast<DWORD>(-1);
            parts.dwUrlPathLength = static_cast<DWORD>(-1);

            if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts))
            {
                return std::unexpected(Failed(std::format("\"{}\" isn't an address", url)));
            }

            const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
            const std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
            // The session keeps connections open, so the next file reuses this one.
            const MCWinHttp::MCHandle connection(WinHttpConnect(_Session.get(), host.c_str(), parts.nPort, 0));

            if (connection == nullptr)
            {
                return std::unexpected(Failed("Connecting", GetLastError()));
            }

            const DWORD flags =
                WINHTTP_FLAG_REFRESH | (parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
            HINTERNET request = WinHttpOpenRequest(connection.get(), send.Post ? PostVerb : GetVerb, path.c_str(),
                                                   nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);

            if (request == nullptr)
            {
                return std::unexpected(Failed("Asking the host", GetLastError()));
            }

            // A POST's redirect is its answer: what it posts goes only to the address asked (MCGet::Post).
            if (send.Post)
            {
                DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;

                if (!WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never)))
                {
                    const DWORD error = GetLastError();
                    WinHttpCloseHandle(request);
                    return std::unexpected(Failed("Asking the host", error));
                }
            }

            // The state outlives every callback: from here on, each way out closes the request and waits for its
            // closing.
            MCRequestState state;
            state.Host = host;
            auto context = reinterpret_cast<DWORD_PTR>(&state);

            if (WinHttpSetStatusCallback(request, OnStatus, CallbackNotices, 0) == WINHTTP_INVALID_STATUS_CALLBACK ||
                !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)))
            {
                const DWORD error = GetLastError();
                WinHttpCloseHandle(request);
                return std::unexpected(Failed("Asking the host", error));
            }

            // Cancelled before: every later transfer fails at once.
            bool cancelledBefore = false;

            {
                const std::scoped_lock lock(_Lock);
                cancelledBefore = _Cancelled;
                _Request = cancelledBefore ? nullptr : request;
            }

            std::expected<void, MCHttpSource::MCGetError> done = std::unexpected(Failed(std::string(StoppedError)));

            if (!cancelledBefore)
            {
                done = Follow(state, send, context, reply);

                const auto stopped = [this]
                {
                    const std::scoped_lock lock(_Lock);
                    return _Cancelled;
                };

                // A connection refused: a firewall's here, or something's further off (checked until a cancel).
                if (!done && done.error().Why == MCHttpSource::MCUnreached::Refused &&
                    !BlockedHere(host, parts.nPort, stopped))
                {
                    done.error().Why = MCHttpSource::MCUnreached::Network;
                }
            }

            bool cancelled = false;

            {
                const std::scoped_lock lock(_Lock);
                cancelled = _Cancelled;

                if (cancelledBefore)
                {
                    WinHttpCloseHandle(request);
                }
                else if (_Request != nullptr)
                {
                    // Otherwise a cancel has closed it already.
                    WinHttpCloseHandle(_Request);
                    _Request = nullptr;
                }
            }

            std::unique_lock lock(state.Lock);
            state.Changed.wait(lock, [&] { return state.Closed; });

            if (cancelled)
            {
                return std::unexpected(Failed(std::string(StoppedError)));
            }

            return done;
        }

        /// <summary>
        /// Starts a step on the request with <paramref name="step"/> (under the lock, while it's still open), then
        /// waits for its end: what it brought, or what failed.
        /// </summary>
        template <typename MCStep>
        std::expected<DWORD, MCHttpSource::MCGetError> Step(MCRequestState& state, std::string_view what,
                                                            const MCStep& step)
        {
            {
                const std::scoped_lock stateLock(state.Lock);
                state.Done = false;
                state.Error = 0;
                state.Bytes = 0;
                state.SecureFlags = 0;
            }

            // A step refused at once is told apart once the lock is let go: Failed asks Windows about its network,
            // and a cancel waits on the lock meanwhile.
            DWORD refused = 0;

            {
                const std::scoped_lock lock(_Lock);

                if (_Request == nullptr)
                {
                    return std::unexpected(Failed(std::string(StoppedError)));
                }

                if (!step(_Request))
                {
                    refused = GetLastError();
                }
            }

            if (refused != 0)
            {
                LogRefusal(state, refused);
                return std::unexpected(Failed(what, refused));
            }

            std::unique_lock stateLock(state.Lock);
            state.Changed.wait(stateLock, [&] { return state.Done || state.Closed; });

            if (!state.Done)
            {
                return std::unexpected(Failed(std::string(StoppedError)));
            }

            if (state.Error != 0)
            {
                // Told apart with the state let go: the callback waits on it meanwhile.
                const DWORD error = state.Error;
                stateLock.unlock();
                LogRefusal(state, error);
                return std::unexpected(Failed(what, error));
            }

            return state.Bytes;
        }

        /// <summary>
        /// A step failed with <paramref name="error"/>: a secure connection refused is logged, why and the certificate
        /// shown, once per host per start (the request asked under the lock; closed by a cancel, it isn't logged).
        /// </summary>
        void LogRefusal(MCRequestState& state, DWORD error)
        {
#ifdef MC_SHARED_INSTALLER
            static_cast<void>(state);
            static_cast<void>(error);
#else
            if (!MCSecureFailure::Refused(error))
            {
                return;
            }

            DWORD flags = 0;

            {
                const std::scoped_lock stateLock(state.Lock);
                flags = state.SecureFlags;
            }

            const std::scoped_lock lock(_Lock);
            MCWinHttp::LogSecureFailure(_Request, state.Host, error, flags);
#endif
        }

        /// <summary>Sends the request and passes the answer to the reply, until it ends or the reply stops it.</summary>
        std::expected<void, MCHttpSource::MCGetError> Follow(MCRequestState& state, const MCSend& send,
                                                             DWORD_PTR context, MCHttpSource::MCReply& reply)
        {
            const std::wstring& headers = send.Headers;
            // The body stays in the caller's keeping until the send's step ends, as WinHTTP asks.
            const auto bodyBytes = static_cast<DWORD>(send.Body.size());
            const auto sent =
                Step(state, "Asking the host",
                     [&](HINTERNET request)
                     {
                         return WinHttpSendRequest(
                                    request, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                    headers.empty() ? 0 : static_cast<DWORD>(-1L),
                                    send.Body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(send.Body.data()),
                                    bodyBytes, bodyBytes, context) != FALSE;
                     });

            if (!sent)
            {
                return std::unexpected(sent.error());
            }

            const auto answered = Step(state, "Waiting for the answer", [](HINTERNET request)
                                       { return WinHttpReceiveResponse(request, nullptr) != FALSE; });

            if (!answered)
            {
                return std::unexpected(answered.error());
            }

            DWORD status = 0;
            std::string contentRange;

            {
                const std::scoped_lock lock(_Lock);

                if (_Request == nullptr)
                {
                    return std::unexpected(Failed(std::string(StoppedError)));
                }

                DWORD statusSize = sizeof(status);

                if (!WinHttpQueryHeaders(_Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                         WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX))
                {
                    return std::unexpected(Failed("Reading the answer's status", GetLastError()));
                }

                contentRange = ContentRange(_Request);
            }

            if (!reply.Status(static_cast<int>(status), contentRange))
            {
                return {};
            }

            std::vector<char> piece(PieceBytes);
            // Once the host has answered, the connection was made: a proxy set answered too.
            const auto reading = [](MCHttpSource::MCGetError error)
            {
                if (error.Why == MCHttpSource::MCUnreached::Proxy)
                {
                    error.Why = MCHttpSource::MCUnreached::Network;
                }

                return std::unexpected(std::move(error));
            };

            for (;;)
            {
                const auto available = Step(state, "Reading the answer", [](HINTERNET request)
                                            { return WinHttpQueryDataAvailable(request, nullptr) != FALSE; });

                if (!available)
                {
                    return reading(available.error());
                }

                if (*available == 0)
                {
                    return {};
                }

                const auto read =
                    Step(state, "Reading the answer",
                         [&](HINTERNET request)
                         {
                             return WinHttpReadData(request, piece.data(),
                                                    static_cast<DWORD>(std::min<size_t>(*available, piece.size())),
                                                    nullptr) != FALSE;
                         });

                if (!read)
                {
                    return reading(read.error());
                }

                if (*read == 0 || !reply.Body({piece.data(), *read}))
                {
                    return {};
                }
            }
        }

        MCWinHttp::MCHandle _Session;
        DWORD _OpenError = 0;
        /// <summary>The request under way (none: none, or a cancel closed it), and whether a cancel came.</summary>
        std::mutex _Lock;
        HINTERNET _Request = nullptr;
        bool _Cancelled = false;
    };
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGet()
{
    return MCMakeHttpGetWaiting(HttpStepTime);
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGetWaiting(std::chrono::milliseconds step)
{
    return std::make_unique<MCWinGet>(step);
}

#endif
