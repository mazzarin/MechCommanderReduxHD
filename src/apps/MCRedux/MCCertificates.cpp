// From Lukas-tek-no-logic's Linux build, pull request 7 (its MCSystemTrustLinux.cpp): the variable and the places. Built
// without the precompiled header, as the platforms' files.
#include "MCCertificates.h"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <mutex>

namespace
{
    /// <summary>The file's place: Debian's and Arch's, Fedora's (new and old), openSUSE's (new and old), Alpine's.</summary>
    constexpr std::array Places = {
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/var/lib/ca-certificates/ca-bundle.pem",
        "/etc/ssl/ca-bundle.pem",
        "/etc/ssl/cert.pem",
    };

    /// <summary>Whether the file is there with something in it (a folder has nothing to read).</summary>
    bool CanRead(const char* path)
    {
        std::ifstream file(path, std::ios::binary);
        return file.peek() != std::ifstream::traits_type::eof();
    }

    /// <summary>Logs that there's no file, the first time (each transfer asks again).</summary>
    void LogMissing(const std::string& where)
    {
        static std::once_flag logged;
        std::call_once(logged,
                       [&where]
                       {
                           SDL_Log("Network: %s (%s): no downloads and no internet games", MCCertificates::Missing,
                                   where.c_str());
                       });
    }
}

std::optional<std::string> MCCertificates::File()
{
    if (const char* const named = std::getenv(FileVariable); named != nullptr && *named != '\0')
    {
        if (CanRead(named))
        {
            return named;
        }

        LogMissing(std::string(FileVariable) + " names " + named);
        return std::nullopt;
    }

    if (const auto place = std::ranges::find_if(Places, &CanRead); place != Places.end())
    {
        return *place;
    }

    LogMissing("none in the places distributions keep them");
    return std::nullopt;
}
