// Built without the precompiled header, as the platforms' files.
#include "MCCurl.h"
#include "MCCertificates.h"

#include "platform/MCTlsThreading.h"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <format>
#include <limits>
#include <optional>
#include <utility>

namespace
{
    constexpr const char* UserAgent = "MechCommander Redux";
    constexpr const char* PlainAddress = "http:";
    constexpr const char* SecureOnly = "https";
    constexpr int MostRedirects = 10;
    /// <summary>CURLOPT_SSL_VERIFYHOST's: the certificate must name the host.</summary>
    constexpr int NameTheHost = 2;

    /// <summary>
    /// Starts curl, once a run, whichever thread asks first. Its start uses Mbed TLS, so the game's locks go in before
    /// it. It's never ended (curl_global_cleanup): that frees Mbed TLS's shared key store, which the room links use.
    /// </summary>
    CURLcode Started()
    {
        static const CURLcode started = []
        {
            MCStartTlsThreading();
            const CURLcode code = curl_global_init(CURL_GLOBAL_DEFAULT);

            if (code != CURLE_OK)
            {
                SDL_Log("Network: curl can't start (%s): no downloads and no internet games", curl_easy_strerror(code));
            }

            return code;
        }();
        return started;
    }

    /// <summary>
    /// What curl counts of a transfer as it moves on: its steps' times, each 0 until it's done, and the bytes both ways,
    /// but no headers. None when curl won't say.
    /// </summary>
    constexpr std::array ProgressInfos = {CURLINFO_NAMELOOKUP_TIME_T,    CURLINFO_CONNECT_TIME_T,
                                          CURLINFO_APPCONNECT_TIME_T,    CURLINFO_PRETRANSFER_TIME_T,
                                          CURLINFO_STARTTRANSFER_TIME_T, CURLINFO_REDIRECT_TIME_T,
                                          CURLINFO_SIZE_UPLOAD_T,        CURLINFO_SIZE_DOWNLOAD_T};
    using MCProgress = std::array<curl_off_t, ProgressInfos.size()>;

    std::optional<MCProgress> Progress(CURL* easy)
    {
        MCProgress progress{};

        for (size_t i = 0; i < ProgressInfos.size(); i++)
        {
            if (curl_easy_getinfo(easy, ProgressInfos[i], &progress[i]) != CURLE_OK)
            {
                return std::nullopt;
            }
        }

        return progress;
    }

    /// <summary>A failure of curl's own workings, not the transfer's.</summary>
    MCCurlRunner::MCEnd Broken(const char* what, CURLMcode code)
    {
        return {.Code = CURLE_FAILED_INIT, .Why = std::format("{}: {}", what, curl_multi_strerror(code))};
    }
}

MCCurlRunner::MCCurlRunner()
{
    if (Started() != CURLE_OK)
    {
        return;
    }

    _Easy = curl_easy_init();
    _Multi = curl_multi_init();

    // A name's lookup given up on ends on a thread of its own, not waited for as this goes.
    if (_Multi != nullptr && curl_multi_setopt(_Multi, CURLMOPT_QUICK_EXIT, 1L) != CURLM_OK)
    {
        curl_multi_cleanup(_Multi);
        _Multi = nullptr;
    }
}

MCCurlRunner::~MCCurlRunner()
{
    Leave();
    curl_easy_cleanup(_Easy);

    if (_Multi != nullptr)
    {
        curl_multi_cleanup(_Multi);
    }
}

void MCCurlRunner::Start(const std::string& url, const char* protocols)
{
    Leave();
    _Refused = {};
    _Error = {};

    if (_Easy == nullptr || _Multi == nullptr)
    {
        Fail(CURLE_FAILED_INIT, "curl couldn't start");
        return;
    }

    curl_easy_reset(_Easy);
    const std::optional<std::string> certificates = MCCertificates::File();

    if (!certificates)
    {
        Fail(CURLE_SSL_CACERT_BADFILE, MCCertificates::Missing);
        return;
    }

    Set<CURLOPT_ERRORBUFFER>(_Error.data());
    Set<CURLOPT_URL>(url.c_str());
    Set<CURLOPT_PROTOCOLS_STR>(protocols);
    Set<CURLOPT_REDIR_PROTOCOLS_STR>(url.starts_with(PlainAddress) ? Http : SecureOnly);
    Set<CURLOPT_MAXREDIRS>(MostRedirects);
    Set<CURLOPT_USERAGENT>(UserAgent);
    Set<CURLOPT_NOSIGNAL>(true);
    // The server's, and an https proxy's. curl's own defaults, said here: nothing in the game sets them another way.
    Set<CURLOPT_SSL_VERIFYPEER>(true);
    Set<CURLOPT_SSL_VERIFYHOST>(NameTheHost);
    Set<CURLOPT_CAINFO>(certificates->c_str());
    Set<CURLOPT_PROXY_SSL_VERIFYPEER>(true);
    Set<CURLOPT_PROXY_SSL_VERIFYHOST>(NameTheHost);
    Set<CURLOPT_PROXY_CAINFO>(certificates->c_str());
}

void MCCurlRunner::Header(const std::string& line)
{
    curl_slist* const grown = curl_slist_append(_Headers, line.c_str());

    if (grown == nullptr)
    {
        Fail(CURLE_OUT_OF_MEMORY, "a header couldn't be added");
        return;
    }

    _Headers = grown;
}

MCCurlRunner::MCEnd MCCurlRunner::Run(std::chrono::milliseconds step)
{
    if (_Refused.Code == CURLE_OK && _Headers != nullptr)
    {
        Set<CURLOPT_HTTPHEADER>(_Headers);
    }

    if (_Cancelled)
    {
        return {.Cancelled = true};
    }

    if (_Refused.Code != CURLE_OK)
    {
        return _Refused;
    }

    if (const CURLMcode code = curl_multi_add_handle(_Multi, _Easy); code != CURLM_OK)
    {
        return Broken("starting the transfer", code);
    }

    _Added = true;
    std::optional<MCProgress> last = Progress(_Easy);
    auto moved = std::chrono::steady_clock::now();
    // Whether the last wait ended with something come, or room for more to go. It counts as moving on too: curl keeps a
    // header's first bytes to itself until the line is whole, and a handshake's.
    int ready = 0;

    while (!_Cancelled)
    {
        int running = 0;

        if (const CURLMcode code = curl_multi_perform(_Multi, &running); code != CURLM_OK)
        {
            return Broken("running the transfer", code);
        }

        int left = 0;

        while (const CURLMsg* const message = curl_multi_info_read(_Multi, &left))
        {
            if (message->msg == CURLMSG_DONE)
            {
                const CURLcode code = message->data.result;

                if (code == CURLE_OK)
                {
                    // Nothing it wrote on the way failed the transfer, so none of it is what fails later (Why).
                    _Error.front() = '\0';
                }

                return {
                    .Code = code, .Why = code == CURLE_OK ? std::string() : Why(code), .Cancelled = _Cancelled.load()};
            }
        }

        // Timed from after the bytes were taken: a reply that takes its time with them isn't the host's.
        const auto now = std::chrono::steady_clock::now();
        const std::optional<MCProgress> progress = Progress(_Easy);

        if (!progress)
        {
            return {.Code = CURLE_FAILED_INIT, .Why = "curl doesn't say how far the transfer is"};
        }

        if (ready > 0 || progress != last)
        {
            last = progress;
            moved = now;
        }

        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(moved + step - now);

        if (remaining.count() <= 0)
        {
            return {.Code = CURLE_OPERATION_TIMEDOUT, .Why = std::format("nothing came in {}", step)};
        }

        if (const CURLMcode code = Wait({}, remaining, ready); code != CURLM_OK)
        {
            return Broken("waiting for the host", code);
        }
    }

    return {.Cancelled = true};
}

void MCCurlRunner::Cancel()
{
    _Cancelled = true;
    Wake();
}

CURLMcode MCCurlRunner::Wait(std::span<curl_waitfd> sockets, std::chrono::milliseconds most)
{
    int ready = 0;
    return Wait(sockets, most, ready);
}

CURLMcode MCCurlRunner::Wait(std::span<curl_waitfd> sockets, std::chrono::milliseconds most, int& ready)
{
    const auto longest = std::clamp<int64_t>(most.count(), 0, std::numeric_limits<int>::max());
    return curl_multi_poll(_Multi, sockets.data(), static_cast<unsigned int>(sockets.size()), static_cast<int>(longest),
                           &ready);
}

void MCCurlRunner::Wake()
{
    if (_Multi == nullptr)
    {
        return;
    }

    if (const CURLMcode code = curl_multi_wakeup(_Multi); code != CURLM_OK)
    {
        // The wait then ends by itself, a step's time later at the most.
        SDL_Log("Network: a transfer couldn't be woken: %s", curl_multi_strerror(code));
    }
}

void MCCurlRunner::Leave()
{
    if (std::exchange(_Added, false))
    {
        if (const CURLMcode code = curl_multi_remove_handle(_Multi, _Easy); code != CURLM_OK)
        {
            SDL_Log("Network: a transfer couldn't be let go: %s", curl_multi_strerror(code));
        }
    }

    curl_slist_free_all(std::exchange(_Headers, nullptr));
}

void MCCurlRunner::Keep(CURLoption option, CURLcode code)
{
    if (code != CURLE_OK)
    {
        const curl_easyoption* const known = curl_easy_option_by_id(option);
        Fail(code, std::format("curl refused {}: {}", known != nullptr ? known->name : "an option",
                               curl_easy_strerror(code)));
    }
}

void MCCurlRunner::Fail(CURLcode code, std::string why)
{
    if (_Refused.Code == CURLE_OK)
    {
        _Refused = {.Code = code, .Why = std::move(why)};
    }
}

int64_t MCCurlRunner::Number(CURLINFO info) const
{
    long value = 0;
    return curl_easy_getinfo(_Easy, info, &value) == CURLE_OK ? value : 0;
}

std::string MCCurlRunner::Why(CURLcode code) const
{
    std::string why = _Error.front() != '\0' ? _Error.data() : curl_easy_strerror(code);

    // One line, for the log: a certificate's faults come a line each.
    while (why.ends_with('\n'))
    {
        why.pop_back();
    }

    std::ranges::replace(why, '\n', ' ');
    return why;
}
