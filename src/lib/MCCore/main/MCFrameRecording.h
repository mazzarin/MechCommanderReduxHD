#pragma once

#include <SDL3/SDL_events.h>

#include <chrono>
#include <expected>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

/// <summary>
/// Port-only (Redux HD): the player's own frame log (platform/MCFrameLog): FRAME LOG's key starts one, in the menus or a
/// battle, and stops it, or it ends by itself after <see cref="Longest"/>. Its time shows at the top of the window while it
/// runs, and it's kept in the user folder's "frame logs". While reports are sent (main/MCTelemetry) a log goes to their
/// server too, packed on a thread of its own a step below the game's, once no battle runs, so it takes nothing from a
/// match; one not taken goes at the next start.
/// </summary>
/// <remarks>Everything on the game's thread.</remarks>
namespace MCFrameRecording
{
    /// <summary>A log ends by itself after this long.</summary>
    inline constexpr std::chrono::minutes Longest{5};

    /// <summary>What the player is told when a log's file can't be made.</summary>
    inline constexpr std::string_view FailedText = "Couldn't save the frame log.";

    /// <summary>The logs' folder in the user folder.</summary>
    std::filesystem::path Folder();
    /// <summary>The logs' folder, made if it isn't there, opened in the system's file browser.</summary>
    void OpenFolder();

    /// <summary>FRAME LOG's key as the player bound it ("ALT+L"); empty with none.</summary>
    std::string KeyLabel();

    /// <summary>FRAME LOG: a log started, or the one running stopped.</summary>
    void Press();
    /// <summary>FRAME LOG's key <paramref name="key"/>, as the menus get it, done; false for any other.</summary>
    bool TakeKey(const SDL_KeyboardEvent& key);
    /// <summary>Whether a log the player started runs.</summary>
    bool Running();
    /// <summary>The log running, if any, ended and kept (the game's end too).</summary>
    void Stop();

    /// <summary>
    /// Each frame: the log's time kept up, its end at <see cref="Longest"/>, and, but while one runs or
    /// <paramref name="inBattle"/>, the next log that waits to be sent.
    /// </summary>
    void Tend(bool inBattle);

    /// <summary>
    /// A log's text <paramref name="log"/> as it's sent: without the labels under the mouse (MCFrameLog::LabelNote).
    /// </summary>
    std::string Sendable(std::string_view log);
    /// <summary><paramref name="text"/> packed (zlib) as base64, or why it can't be.</summary>
    std::expected<std::string, std::string> Packed(std::string_view text);

    /// <summary>The words shown over the window now, empty with none (tests).</summary>
    std::string Words();
    /// <summary>The tests' clock instead of the system's (none: the system's again), set while no log runs.</summary>
    void SetClockForTests(std::function<std::chrono::steady_clock::time_point()> clock);
    /// <summary>As after a start, for the tests: the logs that wait to be sent are looked for again.</summary>
    void StartAgainForTests();
}
