// Built without the precompiled header, as the other platforms' backends.
#include "MCCurl.h"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <dlfcn.h>

namespace
{
    /// <summary>libcurl's name since 2006, and Debian's for a build with GnuTLS alone installed.</summary>
    constexpr std::array LibraryNames = {"libcurl.so.4", "libcurl-gnutls.so.4"};
    /// <summary>The oldest with the options used (7.85, August 2022: CURLOPT_PROTOCOLS_STR).</summary>
    constexpr unsigned int LeastVersion = 0x075500;
    constexpr const char* UserAgent = "MechCommander Redux";
    constexpr long MostRedirects = 10;
    /// <summary>How long a wait goes on before a step's time is looked at again (a cancel ends the wait itself).</summary>
    constexpr std::chrono::milliseconds LongestPoll{250};

    template <typename T> bool Load(void* library, const char* name, T& function)
    {
        function = reinterpret_cast<T>(dlsym(library, name));
        return function != nullptr;
    }

    bool LoadAll(void* library, MCCurl& curl)
    {
        return Load(library, "curl_easy_init", curl.EasyInit) && Load(library, "curl_easy_cleanup", curl.EasyCleanup) &&
               Load(library, "curl_easy_reset", curl.EasyReset) && Load(library, "curl_easy_setopt", curl.EasySetopt) &&
               Load(library, "curl_easy_getinfo", curl.EasyGetinfo) &&
               Load(library, "curl_easy_strerror", curl.EasyStrerror) &&
               Load(library, "curl_easy_send", curl.EasySend) && Load(library, "curl_easy_recv", curl.EasyRecv) &&
               Load(library, "curl_multi_init", curl.MultiInit) &&
               Load(library, "curl_multi_cleanup", curl.MultiCleanup) &&
               Load(library, "curl_multi_add_handle", curl.MultiAdd) &&
               Load(library, "curl_multi_remove_handle", curl.MultiRemove) &&
               Load(library, "curl_multi_perform", curl.MultiPerform) &&
               Load(library, "curl_multi_poll", curl.MultiPoll) &&
               Load(library, "curl_multi_wakeup", curl.MultiWakeup) &&
               Load(library, "curl_multi_info_read", curl.MultiInfoRead) &&
               Load(library, "curl_slist_append", curl.SlistAppend) &&
               Load(library, "curl_slist_free_all", curl.SlistFreeAll);
    }

    /// <summary>The library, never unloaded once it's used: its threads may outlive the last transfer.</summary>
    std::unique_ptr<const MCCurl> Open()
    {
        for (const char* const name : LibraryNames)
        {
            void* const library = dlopen(name, RTLD_NOW | RTLD_LOCAL);

            if (library == nullptr)
            {
                continue;
            }

            auto curl = std::make_unique<MCCurl>();
            decltype(&curl_global_init) init = nullptr;
            decltype(&curl_version_info) version = nullptr;

            if (LoadAll(library, *curl) && Load(library, "curl_global_init", init) &&
                Load(library, "curl_version_info", version) && version(CURLVERSION_NOW)->version_num >= LeastVersion &&
                init(CURL_GLOBAL_DEFAULT) == CURLE_OK)
            {
                return curl;
            }

            SDL_Log("Network: %s can't be used (older than 7.85?)", name);
            dlclose(library);
        }

        SDL_Log("Network: no libcurl on this system: no updates' downloads and no internet games");
        return nullptr;
    }

    /// <summary>What shows a transfer moved on: its steps' times, 0 until each is done, and the bytes both ways.</summary>
    std::array<curl_off_t, 6> Progress(const MCCurl& curl, CURL* easy)
    {
        std::array<curl_off_t, 6> progress{};
        constexpr std::array Infos = {CURLINFO_NAMELOOKUP_TIME_T,  CURLINFO_CONNECT_TIME_T, CURLINFO_APPCONNECT_TIME_T,
                                      CURLINFO_PRETRANSFER_TIME_T, CURLINFO_SIZE_UPLOAD_T,  CURLINFO_SIZE_DOWNLOAD_T};

        for (size_t i = 0; i < Infos.size(); i++)
        {
            curl.EasyGetinfo(easy, Infos[i], &progress[i]);
        }

        return progress;
    }
}

const MCCurl* MCCurl::Get()
{
    static const std::unique_ptr<const MCCurl> loaded = Open();
    return loaded.get();
}

void MCCurlHeaders::Add(const std::string& line)
{
    if (curl_slist* const list = _Curl.SlistAppend(_List, line.c_str()); list != nullptr)
    {
        _List = list;
    }
}

MCCurlRunner::MCCurlRunner(const MCCurl& curl) : _Curl(curl), _Easy(curl.EasyInit()), _Multi(curl.MultiInit())
{
}

MCCurlRunner::~MCCurlRunner()
{
    Leave();

    if (_Easy != nullptr)
    {
        _Curl.EasyCleanup(_Easy);
    }

    if (_Multi != nullptr)
    {
        _Curl.MultiCleanup(_Multi);
    }
}

void MCCurlRunner::Fresh(const std::string& url)
{
    Leave();
    _Curl.EasyReset(_Easy);
    _Curl.EasySetopt(_Easy, CURLOPT_URL, url.c_str());
    _Curl.EasySetopt(_Easy, CURLOPT_PROTOCOLS_STR, "http,https");
    _Curl.EasySetopt(_Easy, CURLOPT_REDIR_PROTOCOLS_STR, url.starts_with("https:") ? "https" : "http,https");
    _Curl.EasySetopt(_Easy, CURLOPT_MAXREDIRS, MostRedirects);
    _Curl.EasySetopt(_Easy, CURLOPT_NOSIGNAL, 1L);
    // A name's lookup given up on is left to end on its own thread, not waited for.
    _Curl.EasySetopt(_Easy, CURLOPT_QUICK_EXIT, 1L);
    _Curl.EasySetopt(_Easy, CURLOPT_CONNECTTIMEOUT_MS, 0L);
    _Curl.EasySetopt(_Easy, CURLOPT_USERAGENT, UserAgent);
}

MCCurlRunner::MCEnd MCCurlRunner::Run(std::chrono::milliseconds step)
{
    if (_Cancelled)
    {
        return {.Cancelled = true};
    }

    if (_Curl.MultiAdd(_Multi, _Easy) != CURLM_OK)
    {
        return {.Code = CURLE_FAILED_INIT};
    }

    _Added = true;
    auto last = Progress(_Curl, _Easy);
    auto moved = std::chrono::steady_clock::now();

    while (!_Cancelled)
    {
        int running = 0;

        if (_Curl.MultiPerform(_Multi, &running) != CURLM_OK)
        {
            return {.Code = CURLE_FAILED_INIT};
        }

        int left = 0;

        while (const CURLMsg* const message = _Curl.MultiInfoRead(_Multi, &left))
        {
            if (message->msg == CURLMSG_DONE)
            {
                return {.Code = message->data.result, .Cancelled = _Cancelled};
            }
        }

        // Timed from after the bytes were taken: a reply that takes its time with them isn't the host's.
        const auto now = std::chrono::steady_clock::now();

        if (const auto progress = Progress(_Curl, _Easy); progress != last)
        {
            last = progress;
            moved = now;
        }

        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(moved + step - now);

        if (remaining.count() <= 0)
        {
            return {.Code = CURLE_OPERATION_TIMEDOUT};
        }

        _Curl.MultiPoll(_Multi, nullptr, 0, static_cast<int>(std::min(remaining, LongestPoll).count()), nullptr);
    }

    return {.Cancelled = true};
}

void MCCurlRunner::Cancel()
{
    _Cancelled = true;

    if (_Multi != nullptr)
    {
        _Curl.MultiWakeup(_Multi);
    }
}

void MCCurlRunner::Leave()
{
    if (_Added)
    {
        _Curl.MultiRemove(_Multi, _Easy);
        _Added = false;
    }
}
