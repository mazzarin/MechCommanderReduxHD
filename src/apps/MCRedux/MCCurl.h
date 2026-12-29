#pragma once

#include <curl/curl.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>

// Port-only (Linux): curl (src/lib/curl-8.24.0), which the downloads (MCHttpGetCurl.cpp) and the internet games go
// through there, as they do through NSURLSession on the Mac and WinHTTP on Windows. It's built in, with the game's Mbed
// TLS. The proxy the environment names applies (https_proxy, all_proxy, no_proxy).
//
// From Lukas-tek-no-logic's Linux build, pull request 7 (its MCCurl).

/// <summary>
/// One transfer at a time, run on the thread that asks and ended at once from any other, with a limit on the wait for
/// each of its steps (curl's own limits count the steps together). Its connections are kept for the next. In order:
/// <see cref="Start"/>, its options (<see cref="Set"/>, <see cref="Header"/>), <see cref="Run"/>, <see cref="Leave"/>.
///
/// Every server's certificate and name are checked, against the system's authorities (MCCertificates.h), and nothing
/// here turns that off: with no file of them no transfer starts. Whatever curl refuses (an option, a header) is kept, and
/// <see cref="Run"/> fails with the first.
///
/// One thread has it: only <see cref="Cancel"/>, <see cref="Cancelled"/> and <see cref="Wake"/> are for others.
/// </summary>
class MCCurlRunner
{
public:
    /// <summary>The addresses a transfer may have (<see cref="Start"/>).</summary>
    static constexpr const char* Http = "http,https";
    static constexpr const char* WebSocket = "ws,wss";

    /// <summary>How a transfer ended.</summary>
    struct MCEnd
    {
        CURLcode Code = CURLE_OK;
        /// <summary>What failed, in curl's words or this runner's (empty: nothing did).</summary>
        std::string Why;
        /// <summary>Ended by <see cref="Cancel"/> (the rest then says nothing).</summary>
        bool Cancelled = false;
    };

    MCCurlRunner();
    ~MCCurlRunner();
    MCCurlRunner(const MCCurlRunner&) = delete;
    MCCurlRunner& operator=(const MCCurlRunner&) = delete;

    /// <summary>
    /// Begins a transfer of <paramref name="url"/>, letting go of the last. Its options are then what each of the game's
    /// has: addresses of <paramref name="protocols"/> alone (<see cref="Http"/>, <see cref="WebSocket"/>), a redirect
    /// followed (if asked for) from https to https alone, the system's authorities, the game's user agent, no signals.
    /// </summary>
    void Start(const std::string& url, const char* protocols);

    /// <summary>
    /// Sets one of curl's options: a number (or a bool), passed in the size its kind takes, or a pointer. curl copies a
    /// string (but CURLOPT_POSTFIELDS' body); anything else pointed at must last until <see cref="Leave"/>.
    /// </summary>
    template <CURLoption Option, typename T> void Set(T value)
    {
        constexpr int Kind = Option / KindStep * KindStep;

        if constexpr (Kind == CURLOPTTYPE_LONG)
        {
            static_assert(std::is_integral_v<T>, "this option takes a number");
            Keep(Option, curl_easy_setopt(_Easy, Option, static_cast<long>(value)));
        }
        else if constexpr (Kind == CURLOPTTYPE_OFF_T)
        {
            static_assert(std::is_integral_v<T>, "this option takes a number");
            Keep(Option, curl_easy_setopt(_Easy, Option, static_cast<curl_off_t>(value)));
        }
        else
        {
            static_assert(std::is_pointer_v<T>, "this option takes a pointer");
            Keep(Option, curl_easy_setopt(_Easy, Option, value));
        }
    }

    /// <summary>Adds a header to the request, "Name: value" ("Name:" leaves out one of curl's own).</summary>
    void Header(const std::string& line);

    /// <summary>
    /// Runs the transfer until it ends, is cancelled, or a step of it (the name found, the connection made and secured,
    /// the request sent, the host's next bytes) takes longer than <paramref name="step"/> (CURLE_OPERATION_TIMEDOUT).
    /// </summary>
    MCEnd Run(std::chrono::milliseconds step);

    /// <summary>From any thread: ends the transfer under way at once, and every later one as it starts.</summary>
    void Cancel();

    bool Cancelled() const { return _Cancelled.load(); }

    /// <summary>
    /// The transfer's handle, for curl's calls on it once it has run: an open WebSocket's messages
    /// (CURLOPT_CONNECT_ONLY; the connection is there until <see cref="Leave"/>).
    /// </summary>
    CURL* Handle() const { return _Easy; }

    /// <summary>
    /// One of the whole numbers curl keeps of a transfer (CURLINFO_RESPONSE_CODE, CURLINFO_OS_ERRNO), until the next
    /// begins; 0 where it has none.
    /// </summary>
    int64_t Number(CURLINFO info) const;

    /// <summary>What <paramref name="code"/> means: what curl last wrote of a failure, or its own few words.</summary>
    std::string Why(CURLcode code) const;

    /// <summary>
    /// Waits, <paramref name="most"/> at the longest, for one of <paramref name="sockets"/> to be ready (their revents
    /// then say which), or for <see cref="Wake"/> or <see cref="Cancel"/>, one since the last wait included.
    /// </summary>
    /// <returns>CURLM_OK, or why it couldn't wait: a loop that went on would spin.</returns>
    CURLMcode Wait(std::span<curl_waitfd> sockets, std::chrono::milliseconds most);

    /// <summary>From any thread: ends the <see cref="Wait"/> under way at once, or else the next.</summary>
    void Wake();

    /// <summary>Lets go of the last transfer: nothing its options pointed at is used from here on.</summary>
    void Leave();

private:
    /// <summary>An option's number is its kind's plus its own, the kinds this far apart.</summary>
    static constexpr int KindStep = CURLOPTTYPE_OBJECTPOINT;

    /// <summary>
    /// The other <see cref="Wait"/>, and in <paramref name="ready"/> how many sockets were, the transfer's own included (a
    /// wake isn't one).
    /// </summary>
    CURLMcode Wait(std::span<curl_waitfd> sockets, std::chrono::milliseconds most, int& ready);

    /// <summary>Keeps the first refusal, for <see cref="Run"/>.</summary>
    void Keep(CURLoption option, CURLcode code);
    void Fail(CURLcode code, std::string why);

    CURL* _Easy = nullptr;
    CURLM* _Multi = nullptr;
    curl_slist* _Headers = nullptr;
    bool _Added = false;
    /// <summary>What curl refused since the transfer began.</summary>
    MCEnd _Refused;
    /// <summary>Where curl writes what failed, its first words kept.</summary>
    std::array<char, CURL_ERROR_SIZE> _Error{};
    std::atomic<bool> _Cancelled = false;
};
