#pragma once

#include "MCAppImage.h"
#include "main/MCUpdater.h"
#include "update/MCProgramDownload.h"

/// <summary>
/// Port-only (Linux): the updater's program half for a copy that runs from its AppImage (main/MCUpdater.h's backend, as
/// Sparkle is the Mac's): INSTALL downloads the new AppImage beside the one running and tries it (MCAppImage.h); it goes
/// in place just before the content is armed, and RESTART or the next start plays it. A new one that doesn't run here
/// leaves the old in its place and is noted, so an update that comes by itself doesn't fetch it again at each start:
/// only INSTALL tries that build again. Two copies started from one AppImage take turns: the second waits for the
/// first's download, then finds the new file in.
/// </summary>
namespace MCAppImageBackend
{
    /// <summary>The build that didn't run on this system, in the game folder.</summary>
    constexpr std::string_view RefusedFile = MCContentList::InUpdateFolder<"program/refused.json">;

    /// <summary>
    /// The backend for the copy started from <paramref name="file"/> (MCAppImage::Running), of version
    /// <paramref name="runningVersion"/> (as shown), playing the game in <paramref name="gameFolder"/> and fetching
    /// programs through <paramref name="sources"/>.
    /// </summary>
    std::unique_ptr<MCUpdater::MCBackend> Make(MCAppImage::MCFile file, std::filesystem::path gameFolder,
                                               std::string runningVersion, MCProgramDownload::MCSourceFor sources,
                                               MCAppImage::MCWaits waits = {});

    /// <summary>
    /// What the player is told when the game can't start again after RESTART: with a version in place (<paramref
    /// name="update"/>, MCUpdater::Status as the game ends), that it's in.
    /// </summary>
    std::string NotStartedText(const MCUpdater::MCStatus& update);
}
