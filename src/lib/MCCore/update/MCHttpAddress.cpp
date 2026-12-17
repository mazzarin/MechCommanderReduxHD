#include "stdafx.h"
#include "update/MCHttpAddress.h"

namespace
{
    constexpr std::string_view SecureScheme = "https";
    constexpr std::string_view PlainScheme = "http";
    constexpr std::string_view SchemeEnd = "://";
    /// <summary>The names this machine goes by: plain http is allowed to them alone.</summary>
    constexpr std::array<std::string_view, 3> ThisMachine = {"127.0.0.1", "localhost", "[::1]"};

    std::string Lower(std::string_view text)
    {
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return lower;
    }
}

std::optional<std::pair<std::string, std::string>> MCHttpSource::SchemeAndHost(std::string_view url)
{
    const size_t schemeEnd = url.find(SchemeEnd);

    if (schemeEnd == std::string_view::npos || schemeEnd == 0)
    {
        return std::nullopt;
    }

    const std::string_view rest = url.substr(schemeEnd + SchemeEnd.size());

    // Before the path: no user part (http://127.0.0.1:80@elsewhere/ is elsewhere), no backslash a transfer may take
    // for a slash, no spaces or controls.
    if (const std::string_view authority = rest.substr(0, rest.find('/'));
        std::ranges::any_of(authority, [](char letter)
                            { return letter == '@' || letter == '\\' || static_cast<unsigned char>(letter) <= ' '; }))
    {
        return std::nullopt;
    }

    // A bracketed address ([::1]) keeps its colons; otherwise the host ends at its port or path.
    const size_t hostEnd = rest.starts_with('[') ? rest.find(']') + 1 : rest.find_first_of(":/");
    const std::string_view host = rest.substr(0, std::min(hostEnd, rest.size()));

    if (host.empty() || (rest.starts_with('[') && hostEnd == 0))
    {
        return std::nullopt;
    }

    return std::pair{Lower(url.substr(0, schemeEnd)), Lower(host)};
}

bool MCHttpSource::Fetchable(std::string_view url)
{
    const auto parts = SchemeAndHost(url);
    return parts && (parts->first == SecureScheme ||
                     (parts->first == PlainScheme && std::ranges::contains(ThisMachine, parts->second)));
}
