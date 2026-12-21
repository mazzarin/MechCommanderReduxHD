#pragma once

// Port-only (0.9.3), Windows: a secure connection WinHTTP refused, logged with why and the certificate shown
// (MCSecureFailure), for the game's WinHTTP users (MCHttpGetWin.cpp, MCTelemetryWin.cpp, MCWebSocketWin.cpp). Apart
// from MCWinHttp.h, which the shared installer builds too. Built without the precompiled header, as they are.

#ifdef _WIN32

#include "MCWinHttp.h"
#include "platform/MCSecureFailure.h"

#include <wincrypt.h>

#pragma comment(lib, "crypt32.lib")

#include <optional>
#include <string>
#include <string_view>

static_assert(MCSecureFailure::SecureFailureError == ERROR_WINHTTP_SECURE_FAILURE &&
              MCSecureFailure::ChannelError == ERROR_WINHTTP_SECURE_CHANNEL_ERROR &&
              MCSecureFailure::InvalidCaError == ERROR_WINHTTP_SECURE_INVALID_CA &&
              MCSecureFailure::WrongNameError == ERROR_WINHTTP_SECURE_CERT_CN_INVALID &&
              MCSecureFailure::InvalidCertificateError == ERROR_WINHTTP_SECURE_INVALID_CERT &&
              MCSecureFailure::DateError == ERROR_WINHTTP_SECURE_CERT_DATE_INVALID);
static_assert(MCSecureFailure::RevocationFailedFlag == WINHTTP_CALLBACK_STATUS_FLAG_CERT_REV_FAILED &&
              MCSecureFailure::InvalidCertificateFlag == WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CERT &&
              MCSecureFailure::RevokedFlag == WINHTTP_CALLBACK_STATUS_FLAG_CERT_REVOKED &&
              MCSecureFailure::InvalidCaFlag == WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA &&
              MCSecureFailure::WrongNameFlag == WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID &&
              MCSecureFailure::DateFlag == WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID &&
              MCSecureFailure::WrongUsageFlag == WINHTTP_CALLBACK_STATUS_FLAG_CERT_WRONG_USAGE &&
              MCSecureFailure::ChannelErrorFlag == WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR);

namespace MCWinHttp
{
    /// <summary>
    /// The certificate <paramref name="request"/>'s host was shown as (WINHTTP_OPTION_SERVER_CERT_CONTEXT, which WinHTTP
    /// keeps after it refused the certificate): whom it's for and who signed it, as Windows names them.
    /// </summary>
    /// <returns>The names, or none when WinHTTP has no certificate (none came, as for a channel refused before one).</returns>
    inline std::optional<MCSecureFailure::MCCertificate> ShownCertificate(HINTERNET request)
    {
        PCCERT_CONTEXT certificate = nullptr;
        DWORD size = sizeof(certificate);

        if (!WinHttpQueryOption(request, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &certificate, &size) ||
            certificate == nullptr)
        {
            return std::nullopt;
        }

        const auto name = [certificate](DWORD flags)
        {
            const DWORD length =
                CertGetNameStringW(certificate, CERT_NAME_SIMPLE_DISPLAY_TYPE, flags, nullptr, nullptr, 0);
            std::wstring text(length, L'\0');

            // The length counts the ending zero (1: no name).
            if (length <= 1 || CertGetNameStringW(certificate, CERT_NAME_SIMPLE_DISPLAY_TYPE, flags, nullptr,
                                                  text.data(), length) <= 1)
            {
                return std::string();
            }

            text.resize(length - 1);
            return Narrow(text);
        };

        MCSecureFailure::MCCertificate shown{.Subject = name(0), .Issuer = name(CERT_NAME_ISSUER_FLAG)};
        CertFreeCertificateContext(certificate);
        return shown;
    }

    /// <summary>
    /// From WinHTTP's thread: a secure failure's flags, kept where the context points (a request's own DWORD), for
    /// requests that follow no other notice (a synchronous one's, WinHttpSendRequest's context).
    /// </summary>
    inline void CALLBACK KeepSecureFlags(HINTERNET, DWORD_PTR context, DWORD notice, LPVOID information, DWORD)
    {
        if (notice == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE && context != 0 && information != nullptr)
        {
            *reinterpret_cast<DWORD*>(context) = *static_cast<const DWORD*>(information);
        }
    }

    /// <summary>
    /// <paramref name="request"/> refused with <paramref name="error"/>: when it's a secure connection refused, logs why
    /// and the certificate shown, once per host per start (MCSecureFailure::Log). From the thread that may call on the
    /// request.
    /// </summary>
    inline void LogSecureFailure(HINTERNET request, std::wstring_view host, DWORD error, DWORD flags)
    {
        MCSecureFailure::Log(Narrow(host), error, flags,
                             [request]
                             {
                                 return request != nullptr ? ShownCertificate(request)
                                                           : std::optional<MCSecureFailure::MCCertificate>();
                             });
    }
}

#endif
