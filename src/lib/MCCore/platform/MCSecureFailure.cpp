#include "stdafx.h"
#include "platform/MCSecureFailure.h"
#include "platform/MCNeverDestroyed.h"

#include <algorithm>
#include <array>
#include <format>
#include <mutex>
#include <set>

namespace
{
    /// <summary>The errors <see cref="MCSecureFailure::Refused"/> takes.</summary>
    constexpr std::array<uint32_t, 6> RefusedErrors = {
        MCSecureFailure::SecureFailureError,      MCSecureFailure::ChannelError,
        MCSecureFailure::InvalidCaError,          MCSecureFailure::WrongNameError,
        MCSecureFailure::InvalidCertificateError, MCSecureFailure::DateError};

    struct MCFlagWords
    {
        uint32_t Flag;
        std::string_view Words;
    };

    /// <summary>Each flag's words, in the order they're written.</summary>
    constexpr std::array<MCFlagWords, 8> FlagWords = {{
        {MCSecureFailure::InvalidCaFlag, "invalid CA"},
        {MCSecureFailure::RevokedFlag, "revoked"},
        {MCSecureFailure::RevocationFailedFlag, "revocation check failed"},
        {MCSecureFailure::WrongNameFlag, "wrong name"},
        {MCSecureFailure::DateFlag, "expired or not yet valid"},
        {MCSecureFailure::ChannelErrorFlag, "channel error"},
        {MCSecureFailure::InvalidCertificateFlag, "invalid certificate"},
        {MCSecureFailure::WrongUsageFlag, "wrong usage"},
    }};

    /// <summary>A certificate's name kept to this many bytes: it's someone else's text.</summary>
    constexpr size_t NameMostBytes = 200;
    constexpr std::string_view Separator = ", ";
    /// <summary>The characters past ASCII that break a line (U+0085, U+2028, U+2029), as UTF-8.</summary>
    constexpr std::string_view NextLine = "\xC2\x85";
    constexpr std::string_view LineSeparator = "\xE2\x80\xA8";
    constexpr std::string_view ParagraphSeparator = "\xE2\x80\xA9";
    constexpr unsigned char Delete = 0x7F;

    /// <summary>Whether <paramref name="byte"/> continues a UTF-8 character.</summary>
    bool Continues(char byte)
    {
        return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
    }

    /// <summary>
    /// <paramref name="name"/> as the log takes it, unambiguous between its quotes: its quotes and backslashes escaped,
    /// anything that breaks a line (a control character, U+0085, U+2028, U+2029) written '?', and no longer than
    /// <see cref="NameMostBytes"/> as written, cut between characters.
    /// </summary>
    std::string Logged(std::string_view name)
    {
        std::string logged;

        for (size_t at = 0; at < name.size();)
        {
            // The character at hand, whole: its first byte and those that continue it.
            size_t length = 1;

            while (at + length < name.size() && Continues(name[at + length]))
            {
                ++length;
            }

            const std::string_view character = name.substr(at, length);
            const auto first = static_cast<unsigned char>(character.front());
            std::string written(character);

            if (character == NextLine || character == LineSeparator || character == ParagraphSeparator || first < ' ' ||
                first == Delete)
            {
                written = "?";
            }
            else if (first == '"' || first == '\\')
            {
                written = {'\\', static_cast<char>(first)};
            }

            if (logged.size() + written.size() > NameMostBytes)
            {
                break;
            }

            logged += written;
            at += length;
        }

        return logged;
    }

    /// <summary>The hosts logged this start (lower case), kept to the process's end: threads log while it ends.</summary>
    struct MCLogged
    {
        std::mutex Lock;
        std::set<std::string, std::less<>> Hosts;
    };

    MCLogged& TheLogged()
    {
        static MCNeverDestroyed<MCLogged> logged;
        return *logged;
    }
}

bool MCSecureFailure::Refused(uint32_t error)
{
    return std::ranges::find(RefusedErrors, error) != RefusedErrors.end();
}

std::string MCSecureFailure::Words(uint32_t flags)
{
    std::string words;
    uint32_t named = 0;

    for (const auto& [flag, flagWords] : FlagWords)
    {
        if ((flags & flag) != 0)
        {
            words += words.empty() ? "" : Separator;
            words += flagWords;
            named |= flag;
        }
    }

    if (const uint32_t others = flags & ~named; others != 0)
    {
        words += words.empty() ? "" : Separator;
        words += std::format("other flags {:#x}", others);
    }

    return words.empty() ? std::string("no reason given") : words;
}

std::string MCSecureFailure::Line(std::string_view host, uint32_t error, uint32_t flags,
                                  const std::optional<MCCertificate>& shown)
{
    std::string line =
        std::format("Secure connection: Windows refused {} (WinHTTP error {}): {}", Logged(host), error, Words(flags));

    if (flags != 0)
    {
        line += std::format(" (flags {:#x})", flags);
    }

    line += shown.has_value() ? std::format("; the certificate shown is for \"{}\", issued by \"{}\"",
                                            Logged(shown->Subject), Logged(shown->Issuer))
                              : std::string("; WinHTTP gave no certificate");
    return line;
}

bool MCSecureFailure::Log(std::string_view host, uint32_t error, uint32_t flags,
                          const std::function<std::optional<MCCertificate>()>& shown)
{
    if (!Refused(error))
    {
        return false;
    }

    std::string key(host);
    std::ranges::transform(key, key.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });

    {
        MCLogged& logged = TheLogged();
        const std::scoped_lock lock(logged.Lock);

        if (!logged.Hosts.insert(std::move(key)).second)
        {
            return false;
        }
    }

    SDL_Log("%s", Line(host, error, flags, shown ? shown() : std::nullopt).c_str());
    return true;
}
