#pragma once

#include <curl/curl.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>

// Port-only (Linux): libcurl, which the updates' downloads (MCHttpGetLinux.cpp), the reports (MCTelemetryLinux.cpp) and
// the internet games' service (MCWebSocketLinux.cpp) go through, as NSURLSession on the Mac and WinHTTP on Windows: the
// system's own, so servers' certificates are checked against the system's roots, and the proxy the environment names
// applies. It's loaded as it's first asked for, so the program starts without it, and one build runs on every
// distribution.

/// <summary>libcurl's functions, as loaded.</summary>
struct MCCurl
{
    decltype(&curl_easy_init) EasyInit = nullptr;
    decltype(&curl_easy_cleanup) EasyCleanup = nullptr;
    decltype(&curl_easy_reset) EasyReset = nullptr;
    decltype(&curl_easy_setopt) EasySetopt = nullptr;
    decltype(&curl_easy_getinfo) EasyGetinfo = nullptr;
    decltype(&curl_easy_strerror) EasyStrerror = nullptr;
    decltype(&curl_easy_send) EasySend = nullptr;
    decltype(&curl_easy_recv) EasyRecv = nullptr;
    decltype(&curl_multi_init) MultiInit = nullptr;
    decltype(&curl_multi_cleanup) MultiCleanup = nullptr;
    decltype(&curl_multi_add_handle) MultiAdd = nullptr;
    decltype(&curl_multi_remove_handle) MultiRemove = nullptr;
    decltype(&curl_multi_perform) MultiPerform = nullptr;
    decltype(&curl_multi_poll) MultiPoll = nullptr;
    decltype(&curl_multi_wakeup) MultiWakeup = nullptr;
    decltype(&curl_multi_info_read) MultiInfoRead = nullptr;
    decltype(&curl_slist_append) SlistAppend = nullptr;
    decltype(&curl_slist_free_all) SlistFreeAll = nullptr;

    /// <summary>libcurl, loaded at the first call; null when the system has none new enough (the log says why).</summary>
    static const MCCurl* Get();

    /// <summary>What a transfer says when <see cref="Get"/> is null.</summary>
    static constexpr const char* Missing = "libcurl isn't installed";
};

/// <summary>A list of a request's headers, freed with this.</summary>
class MCCurlHeaders
{
public:
    explicit MCCurlHeaders(const MCCurl& curl) : _Curl(curl) {}
    ~MCCurlHeaders() { _Curl.SlistFreeAll(_List); }
    MCCurlHeaders(const MCCurlHeaders&) = delete;
    MCCurlHeaders& operator=(const MCCurlHeaders&) = delete;

    void Add(const std::string& line);
    curl_slist* List() const { return _List; }

private:
    const MCCurl& _Curl;
    curl_slist* _List = nullptr;
};

/// <summary>
/// One transfer at a time, run on the thread that asks and ended at once from any other, with the wait for each of its
/// steps (libcurl's own timeouts count the steps together, or in whole seconds). Its connections are kept for the next.
/// </summary>
class MCCurlRunner
{
public:
    /// <summary>How a transfer ended.</summary>
    struct MCEnd
    {
        CURLcode Code = CURLE_OK;
        /// <summary>Ended by <see cref="Cancel"/> (Code then says nothing).</summary>
        bool Cancelled = false;
    };

    explicit MCCurlRunner(const MCCurl& curl);
    ~MCCurlRunner();
    MCCurlRunner(const MCCurlRunner&) = delete;
    MCCurlRunner& operator=(const MCCurlRunner&) = delete;

    /// <summary>The transfer's handle, its options as <see cref="Fresh"/> left them.</summary>
    CURL* Handle() const { return _Easy; }

    /// <summary>Whether libcurl gave its handles.</summary>
    bool Made() const { return _Easy != nullptr && _Multi != nullptr; }

    /// <summary>
    /// The handle's options back to what every request of the game's has: http and https alone (redirects to https
    /// alone from there), no signals, the game's user agent.
    /// </summary>
    void Fresh(const std::string& url);

    /// <summary>
    /// Runs the transfer until it ends, is cancelled, or a step of it (the name found, the connection made and secured,
    /// the request sent, the host's next bytes) takes longer than <paramref name="step"/> (CURLE_OPERATION_TIMEDOUT).
    /// </summary>
    MCEnd Run(std::chrono::milliseconds step);

    /// <summary>From any thread: ends the transfer under way at once, and every later one as it starts.</summary>
    void Cancel();

    bool Cancelled() const { return _Cancelled.load(); }

    /// <summary>Lets go of the last transfer's connection, where it's the caller's to use (CURLOPT_CONNECT_ONLY).</summary>
    void Leave();

private:
    const MCCurl& _Curl;
    CURL* _Easy = nullptr;
    CURLM* _Multi = nullptr;
    bool _Added = false;
    std::atomic<bool> _Cancelled = false;
};
