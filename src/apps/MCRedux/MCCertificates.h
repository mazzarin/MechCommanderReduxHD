#pragma once

#include <optional>
#include <string>

/// <summary>
/// Port-only (Linux): where this computer keeps the certificate authorities it trusts. Windows and macOS check a
/// server's certificate themselves; on Linux each program reads the distribution's file of them, whose place differs from
/// one to another. Without it no server is trusted, so nothing is connected to (MCCurl.h).
/// </summary>
namespace MCCertificates
{
    /// <summary>The variable that names another file, as OpenSSL's programs read it.</summary>
    constexpr const char* FileVariable = "SSL_CERT_FILE";

    /// <summary>What a connection says when there's no file.</summary>
    constexpr const char* Missing = "this system's trusted certificates can't be found";

    /// <summary>
    /// The file of the authorities' certificates, in PEM: the one <see cref="FileVariable"/> names, or none where that
    /// can't be read (never the system's instead); without it, the first of the distributions' places that can. Looked
    /// for at each call. The first time there's none, the log says so.
    /// </summary>
    std::optional<std::string> File();
}
