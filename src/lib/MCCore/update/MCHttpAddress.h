#pragma once

// Standard headers only: the shared installer (apps/MCInstaller) holds its addresses to these rules too, and is built
// with none of the content's code.
#include <optional>
#include <string>
#include <string_view>
#include <utility>

/// <summary>Port-only: which addresses the updates' downloads are made from (update/MCHttpSource.h).</summary>
namespace MCHttpSource
{
    /// <summary>
    /// The scheme and host of <paramref name="url"/> ("https", "example.com"), when it has them, and nothing before its
    /// path that could name another host: a user part ('@'), a backslash, a space or a control.
    /// </summary>
    std::optional<std::pair<std::string, std::string>> SchemeAndHost(std::string_view url);

    /// <summary>
    /// Whether <paramref name="url"/> may be fetched: https, or http to this machine (the tests' and a trial's host).
    /// </summary>
    bool Fetchable(std::string_view url);
}
