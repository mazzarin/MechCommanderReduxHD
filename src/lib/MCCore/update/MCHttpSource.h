#pragma once

#include "lib/MCRetryDelay.h"
#include "update/MCContentStage.h"
#include "update/MCHttpAddress.h"
#include "update/MCHttpTransfer.h"

/// <summary>
/// Port-only: the release's host over HTTP (SPEC-install-and-updates.md's Hosting: the downloads Worker), its files
/// fetched by name under one address and a cut-off download resumed with a byte range, and the mirrors release.json
/// names (its Mirrors): each file under lists/, zips/ and patches/ starts from a host picked at random, ours among
/// them, and one that fails there goes on from the next, by range. The key list and release.json come from ours, and
/// from the fallback (GitHub's latest release) where ours doesn't answer, never from a mirror. The rules are here; the
/// transfer is the platform's (<c>MCGet</c>: NSURLSession on the Mac, WinHTTP on Windows, curl on Linux), so all follow
/// them alike (update/MCHttpTransfer.h). Only https, but for http to this machine (the tests' server): what arrives is checked
/// against the signed files whatever carries it, and https keeps what a player fetches private. A failure that may pass
/// (a lost connection, a timeout, the host's 5xx, 408 or 429) goes to the next host at once, and once every host has
/// failed it is tried again, waiting longer each time (a wait drawn at random from the last part of its longest, so
/// players cut off at once don't all come back at once) and resuming where the bytes stopped, through an outage of a
/// couple of minutes by the clock, each try's own time counted (<see cref="MCRetries"/>), told as it goes
/// (MCContentStage::MCSource::WatchRetries); any other (a missing file, one not as the list has it) leaves that host
/// out for the file, and fails it once every host is out.
/// </summary>
namespace MCHttpSource
{
    /// <summary>
    /// The first wait to try again, the longest, and the outage the tries ride out: by the clock, from a file's first
    /// try or its last bytes, the tries' own time (a connection's timeout) counted as well as the waits.
    /// </summary>
    constexpr std::chrono::milliseconds FirstRetryWait = std::chrono::seconds(1);
    constexpr std::chrono::milliseconds LongestRetryWait = std::chrono::seconds(30);
    constexpr std::chrono::milliseconds OutageRiddenOut = std::chrono::minutes(2);

    /// <summary>
    /// How a source tries again after failures that may pass, each a round of the hosts that all failed: waits doubling
    /// from <see cref="First"/> up to <see cref="Longest"/> (MCRetryDelay), each drawn from the last
    /// <see cref="Jitter"/> share of its longest, none past the ride-out, until <see cref="RideOut"/> has gone by since
    /// the file's first try (at a round's end): a connection that times out each try takes little longer than one
    /// refused at once. A try that brought bytes further than any before starts it over from its end, so a long download
    /// survives many cuts.
    /// </summary>
    struct MCRetries
    {
        std::chrono::milliseconds First = FirstRetryWait;
        std::chrono::milliseconds Longest = LongestRetryWait;
        std::chrono::milliseconds RideOut = OutageRiddenOut;
        double Jitter = MCRetryDelay::DefaultJitter;
    };

    /// <summary>
    /// The longest each wait before a try again after a run of failures is, in order, until they add up to the
    /// ride-out: the waits a source makes without jitter when its tries take no time, after which it gives up (with
    /// jitter it makes more, shorter; with tries that take time, fewer, the last cut short at the ride-out).
    /// </summary>
    std::vector<std::chrono::milliseconds> RetryWaits(const MCRetries& retries = {});

    /// <summary>The first byte a part's Content-Range names ("bytes 100-199/1000": 100), or none.</summary>
    std::optional<uint64_t> RangeFirst(std::string_view contentRange);

    /// <summary>Makes a platform's transfer (MCMakeHttpGet).</summary>
    using MCGetMaker = std::function<std::unique_ptr<MCGet>()>;

    /// <summary>
    /// Picks the host a file starts from: given how many it may come from (ours first, then the mirrors in
    /// release.json's order, less those passed over for it), the place of one (wrapped round when past them).
    /// </summary>
    using MCPick = std::function<size_t(size_t hosts)>;

    /// <summary>The folders a mirror serves, at the paths ours does: a file under one may come from any host.</summary>
    constexpr std::array<std::string_view, 3> MirroredFolders = {"lists/", "zips/", "patches/"};

    /// <summary>Whether the hosted file <paramref name="name"/> may come from a mirror (it's under MirroredFolders).</summary>
    bool Mirrored(std::string_view name);

    /// <summary>
    /// <paramref name="address"/> as the folder of a source's files, without a trailing '/'; or why it can't be one:
    /// not a folder's address (a query, a fragment, a user part), or not https, nor http to this machine.
    /// </summary>
    std::expected<std::string, std::string> FolderAddress(std::string_view address);

    /// <summary>
    /// The source whose files are under <paramref name="address"/> ("https://host/folder"), fetched through
    /// transfers <paramref name="makeGet"/> makes: one for it, and one for each source made from it (Another), each
    /// trying again as <paramref name="retries"/> says. Once given mirrors (UseMirrors: those FolderAddress refuses
    /// left out, logged), <paramref name="pick"/> picks the host each file starts from (none: at random).
    /// <paramref name="releaseFallback"/> (none when empty) is another host's folder holding the key list and
    /// release.json alone: the two are read there together (MCSource::ReadSigned) at once when ours fails either, before
    /// ours is tried again. Both are signed, and the updater takes none older than it has read, so an old copy there
    /// changes nothing.
    /// </summary>
    /// <returns>The source, or why an address can't be one (not https, nor http to this machine).</returns>
    std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string> Make(std::string_view address,
                                                                               MCGetMaker makeGet,
                                                                               const MCRetries& retries = {},
                                                                               MCPick pick = {},
                                                                               std::string_view releaseFallback = {});
}
