// From Lukas-tek-no-logic's Linux build, pull request 7. Built without the precompiled header, as the other platforms'.
#include "MCSystemTrustLinux.h"
#include "MCCertificates.h"

#include "platform/MCTlsThreading.h"

#include <SDL3/SDL_log.h>
#include <array>
#include <mbedtls/error.h>
#include <mbedtls/oid.h>
#include <mbedtls/x509_crt.h>
#include <mutex>
#include <optional>
#include <string>

namespace
{
    constexpr size_t MostText = 512;

    /// <summary>Certificates one after another, freed with this.</summary>
    struct MCCertificateChain
    {
        mbedtls_x509_crt Certificates{};

        MCCertificateChain() { mbedtls_x509_crt_init(&Certificates); }
        ~MCCertificateChain() { mbedtls_x509_crt_free(&Certificates); }
        MCCertificateChain(const MCCertificateChain&) = delete;
        MCCertificateChain& operator=(const MCCertificateChain&) = delete;

        bool Empty() const { return Certificates.raw.p == nullptr; }
    };

    std::string ErrorText(int code)
    {
        std::array<char, MostText> text{};
        mbedtls_strerror(code, text.data(), text.size());
        return text.data();
    }

    /// <summary>What a check's flags say, on one line.</summary>
    std::string Refusals(uint32_t flags)
    {
        std::array<char, MostText> text{};
        mbedtls_x509_crt_verify_info(text.data(), text.size(), "", flags);
        std::string line = text.data();

        while (line.ends_with('\n'))
        {
            line.pop_back();
        }

        for (size_t at = line.find('\n'); at != std::string::npos; at = line.find('\n', at))
        {
            line.replace(at, 1, "; ");
        }

        return line.empty() ? "this system doesn't trust it" : line;
    }

    class MCCertificateFileTrust final : public MCTlsLink::MCTrust
    {
    public:
        std::string Check(std::span<const std::span<const uint8_t>> chain, std::string_view host) const override
        {
            // Mbed TLS's locks are the game's (nothing, when a link has handed them over already).
            MCStartTlsThreading();

            if (const std::string unread = ReadAuthorities(); !unread.empty())
            {
                return unread;
            }

            if (chain.empty() || host.empty())
            {
                return "nothing to check";
            }

            MCCertificateChain sent;

            for (const std::span<const uint8_t> der : chain)
            {
                if (mbedtls_x509_crt_parse_der(&sent.Certificates, der.data(), der.size()) != 0)
                {
                    return "a certificate the server sent can't be read";
                }
            }

            uint32_t flags = 0;
            const std::string name(host);

            if (const int code = mbedtls_x509_crt_verify(&sent.Certificates, &_Authorities.Certificates, nullptr,
                                                         name.c_str(), &flags, nullptr, nullptr);
                code != 0)
            {
                return code == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED ? Refusals(flags) : ErrorText(code);
            }

            if (mbedtls_x509_crt_check_extended_key_usage(&sent.Certificates, MBEDTLS_OID_SERVER_AUTH,
                                                          MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH)) != 0)
            {
                return "its certificate isn't for a server";
            }

            return {};
        }

    private:
        /// <summary>
        /// Reads the system's authorities, at the first check that finds their file; from then on they're kept. Those
        /// Mbed TLS can't read (of an algorithm it hasn't) are left out.
        /// </summary>
        /// <returns>Why there are none, or nothing.</returns>
        std::string ReadAuthorities() const
        {
            const std::scoped_lock lock(_Reading);

            if (!_Authorities.Empty())
            {
                return {};
            }

            const std::optional<std::string> file = MCCertificates::File();

            if (!file)
            {
                return MCCertificates::Missing;
            }

            const int unread = mbedtls_x509_crt_parse_file(&_Authorities.Certificates, file->c_str());

            if (_Authorities.Empty())
            {
                SDL_Log("Network: no certificate in %s can be read (%s)", file->c_str(), ErrorText(unread).c_str());
                return "this system's trusted certificates can't be read";
            }

            return {};
        }

        mutable std::mutex _Reading;
        mutable MCCertificateChain _Authorities;
    };
}

std::unique_ptr<MCTlsLink::MCTrust> MCMakeCertificateFileTrust()
{
    return std::make_unique<MCCertificateFileTrust>();
}

#ifdef __linux__
std::unique_ptr<MCTlsLink::MCTrust> MCMakeSystemTrust()
{
    return MCMakeCertificateFileTrust();
}
#endif
