#pragma once

// Kept to the standard library: Windows' WinHTTP users include it without the precompiled header (MCWinHttp.h).
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

/// <summary>
/// Port-only (0.9.3: a player's first start, every request to our downloads refused with WinHTTP error 12175): why
/// Windows refused a secure connection, and the certificate it was shown, written to the log (which the first start's
/// A, B, C copies), so the refusal names what stood between: an antivirus or filter scanning https with a certificate of
/// its own is that certificate's issuer. Once per host per start, never on each try again. WinHTTP's numbers are
/// written here so the words are tested on every platform; MCWinHttp.h checks them against winhttp.h's.
/// </summary>
namespace MCSecureFailure
{
    /// <summary>WinHTTP's errors for a secure connection refused (ERROR_WINHTTP_SECURE_*).</summary>
    inline constexpr uint32_t SecureFailureError = 12175;
    inline constexpr uint32_t ChannelError = 12157;
    inline constexpr uint32_t InvalidCaError = 12045;
    inline constexpr uint32_t WrongNameError = 12038;
    inline constexpr uint32_t InvalidCertificateError = 12169;
    inline constexpr uint32_t DateError = 12037;

    /// <summary>Why, as WINHTTP_CALLBACK_STATUS_SECURE_FAILURE's flags say (WINHTTP_CALLBACK_STATUS_FLAG_*).</summary>
    inline constexpr uint32_t RevocationFailedFlag = 0x1;
    inline constexpr uint32_t InvalidCertificateFlag = 0x2;
    inline constexpr uint32_t RevokedFlag = 0x4;
    inline constexpr uint32_t InvalidCaFlag = 0x8;
    inline constexpr uint32_t WrongNameFlag = 0x10;
    inline constexpr uint32_t DateFlag = 0x20;
    inline constexpr uint32_t WrongUsageFlag = 0x40;
    inline constexpr uint32_t ChannelErrorFlag = 0x80000000;

    /// <summary>The certificate a host was shown as: whom it's for, and who signed it.</summary>
    struct MCCertificate
    {
        std::string Subject;
        std::string Issuer;
    };

    /// <summary>Whether WinHTTP's <paramref name="error"/> is a secure connection refused.</summary>
    bool Refused(uint32_t error);

    /// <summary>
    /// <paramref name="flags"/> in words, in turn ("invalid CA, wrong name"); bits WinHTTP doesn't name as a number; none
    /// as "no reason given".
    /// </summary>
    std::string Words(uint32_t flags);

    /// <summary>
    /// The log's line for <paramref name="host"/> refused with <paramref name="error"/> for <paramref name="flags"/>,
    /// and the certificate <paramref name="shown"/> (none: WinHTTP gave none).
    /// </summary>
    std::string Line(std::string_view host, uint32_t error, uint32_t flags, const std::optional<MCCertificate>& shown);

    /// <summary>
    /// From any thread: logs <see cref="Line"/> when <paramref name="error"/> is a secure connection refused and it's
    /// <paramref name="host"/>'s first this start (any case); <paramref name="shown"/> is asked only then.
    /// </summary>
    /// <returns>Whether it logged.</returns>
    bool Log(std::string_view host, uint32_t error, uint32_t flags,
             const std::function<std::optional<MCCertificate>()>& shown);
}
