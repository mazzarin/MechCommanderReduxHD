// Linux's trust in a server's certificates (MCSystemTrust.h): Mbed TLS's check of the chain for the host, against the
// authorities the distribution trusts, whose bundle OpenSSL's programs and browsers' packages read too. Built without
// the precompiled header, as the other platforms'.
#include "MCSystemTrust.h"

#include "platform/MCTlsThreading.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mbedtls/error.h>
#include <mbedtls/oid.h>
#include <mbedtls/x509_crt.h>
#include <mutex>
#include <string>

namespace
{
    /// <summary>The variable that names another bundle, as OpenSSL reads it.</summary>
    constexpr const char* BundleVariable = "SSL_CERT_FILE";
    /// <summary>The bundle's place: Debian's and Arch's, Fedora's (new and old), openSUSE's, Alpine's.</summary>
    constexpr std::array Bundles = {
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/var/lib/ca-certificates/ca-bundle.pem",
        "/etc/ssl/ca-bundle.pem",
        "/etc/ssl/cert.pem",
    };

    constexpr size_t MostText = 512;

    /// <summary>Certificates, freed with this.</summary>
    struct MCCertificates
    {
        mbedtls_x509_crt Chain{};

        MCCertificates() { mbedtls_x509_crt_init(&Chain); }
        ~MCCertificates() { mbedtls_x509_crt_free(&Chain); }
        MCCertificates(const MCCertificates&) = delete;
        MCCertificates& operator=(const MCCertificates&) = delete;
    };

    std::string ErrorText(int code)
    {
        std::array<char, MostText> text{};
        mbedtls_strerror(code, text.data(), text.size());
        return text.data();
    }

    class MCLinuxTrust final : public MCTlsLink::MCTrust
    {
    public:
        std::string Check(std::span<const std::span<const uint8_t>> chain, std::string_view host) const override
        {
            // Read at the first check, and kept.
            std::call_once(_Read, [this] { ReadAuthorities(); });

            if (_Authorities.Chain.raw.p == nullptr)
            {
                return "this system's trusted certificates can't be found";
            }

            if (chain.empty())
            {
                return "the server sent no certificate";
            }

            MCCertificates sent;

            for (const std::span<const uint8_t> der : chain)
            {
                if (mbedtls_x509_crt_parse_der(&sent.Chain, der.data(), der.size()) != 0)
                {
                    return "a certificate the server sent can't be read";
                }
            }

            uint32_t flags = 0;
            const std::string name(host);

            if (const int code = mbedtls_x509_crt_verify(&sent.Chain, &_Authorities.Chain, nullptr, name.c_str(),
                                                         &flags, nullptr, nullptr);
                code != 0)
            {
                return flags != 0 ? Refusals(flags) : ErrorText(code);
            }

            if (mbedtls_x509_crt_check_extended_key_usage(&sent.Chain, MBEDTLS_OID_SERVER_AUTH,
                                                          MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH)) != 0)
            {
                return "its certificate isn't for a server";
            }

            return {};
        }

    private:
        /// <summary>What a check's flags say, on one line.</summary>
        static std::string Refusals(uint32_t flags)
        {
            std::array<char, MostText> text{};
            mbedtls_x509_crt_verify_info(text.data(), text.size(), "", flags);
            std::string line = text.data();

            while (!line.empty() && line.back() == '\n')
            {
                line.pop_back();
            }

            for (size_t at = line.find('\n'); at != std::string::npos; at = line.find('\n', at))
            {
                line.replace(at, 1, "; ");
            }

            return line.empty() ? "this system doesn't trust it" : line;
        }

        void ReadAuthorities() const
        {
            // The locks Mbed TLS takes are the game's (a no-op when a link has handed them over already).
            MCStartTlsThreading();

            if (const char* const named = std::getenv(BundleVariable); named != nullptr && *named != '\0')
            {
                // The one named, or none: never the system's instead.
                ReadBundle(named);
                return;
            }

            for (const char* const bundle : Bundles)
            {
                if (ReadBundle(bundle))
                {
                    return;
                }
            }
        }

        /// <summary>Reads a bundle's certificates; those Mbed TLS can't read (an algorithm of its own) are left out.</summary>
        bool ReadBundle(const char* path) const
        {
            std::ifstream file(path, std::ios::binary);
            const std::string pem{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            // PEM's length takes in the end of its text.
            return !pem.empty() &&
                   mbedtls_x509_crt_parse(&_Authorities.Chain, reinterpret_cast<const unsigned char*>(pem.c_str()),
                                          pem.size() + 1) >= 0 &&
                   _Authorities.Chain.raw.p != nullptr;
        }

        mutable std::once_flag _Read;
        mutable MCCertificates _Authorities;
    };
}

std::unique_ptr<MCTlsLink::MCTrust> MCMakeSystemTrust()
{
    return std::make_unique<MCLinuxTrust>();
}
