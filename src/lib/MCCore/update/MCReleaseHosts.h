#pragma once

#include <array>
#include <cstdint>
#include <string_view>

/// <summary>
/// Port-only: where a release is read from and whose signature says it's ours (SPEC-install-and-updates.md's Hosting,
/// Signing keys and The shared installer), for the game (apps/MCRedux/Main.cpp) and the shared installer
/// (apps/MCInstaller). Never changed: every copy and every installer already out holds them, so a host, a repository or a
/// key here is kept for good. Only <see cref="LowestKeyListIssue"/> moves, and only up.
/// </summary>
namespace MCReleaseHosts
{
    /// <summary>
    /// The downloads Worker (tools/cloudflare/downloads in the workspace), laid out as the release script writes it: the
    /// key list, release.json and the content.
    /// </summary>
    constexpr std::string_view Downloads = "https://mechcommander-redux-downloads.mazzarin.workers.dev";

    /// <summary>
    /// The latest GitHub release's files: the key list and release.json again, for when the Worker doesn't answer, and
    /// the shared installer's windows.json. It holds no content.
    /// </summary>
    constexpr std::string_view LatestRelease =
        "https://github.com/mazzarin/MechCommanderReduxHD/releases/latest/download";

    /// <summary>
    /// The signed files that say which release is current, by the same names on both hosts: the only ones the game reads
    /// from GitHub.
    /// </summary>
    constexpr std::string_view KeyListName = "keys.json";
    constexpr std::string_view ReleasesName = "release.json";

    /// <summary>The page a player downloads from by hand, and its address as a player reads and types it.</summary>
    constexpr std::string_view DownloadPage = "https://github.com/mazzarin/MechCommanderReduxHD/releases/latest";
    constexpr std::string_view DownloadPageTyped = "github.com/mazzarin/MechCommanderReduxHD/releases";
    static_assert(DownloadPage.contains(DownloadPageTyped));

    /// <summary>
    /// The root keys' public halves (base64), one of which signs the key list: the root key made 4 Nov 2026, kept
    /// offline. A game without one updates no content and takes no lock, and the Mac's Sparkle updates the program alone.
    /// </summary>
    constexpr std::array<std::string_view, 1> RootKeys = {"XRHmDBox9rew2PKwZEWSV7OygkHBplwIC4Ugl1Dvll0="};

    /// <summary>The map editor's guide, the newest release's, which its Help opens (MCEditor's EditorGuide.h).</summary>
    constexpr std::string_view EditorGuide = "https://github.com/mazzarin/MechCommanderReduxHD/blob/HD/EDITOR.md";
    /// <summary>
    /// The lowest key list issue this build takes, even on a fresh install with none kept (Signing keys' "Each build's
    /// floor"): a release fixing a security bug comes with a key list raising its lowest release, and raises this to
    /// that list's issue, so the older files can't be served to it again. The shared installer has the issue in force
    /// when its one build is made.
    /// </summary>
    constexpr uint64_t LowestKeyListIssue = 1;
}
