#pragma once

#include "lib/MCOptionalRef.h"
#include "update/MCUpdateWork.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only: the first start of a copy an installer prepared (update/MCContentUpdater.h's AwaitsInstall). The game's
/// content is downloaded before anything opens, so its art and fonts may not be there yet: a small window of its own,
/// drawn with SDL's 2D renderer and its built-in text, shows the progress: how much is in, the speed and the time left.
/// Before anything can be measured a block goes to and fro on its bar; while a file is tried again, a line under it
/// says so, and the download gives up a couple of minutes after its last bytes (update/MCHttpSource.h). Closing it
/// stops the download, and the next start carries on where it stopped. A download that fails says in the same window
/// what's wrong, in plain words, over TRY AGAIN and QUIT (<see cref="RunAsking"/>). The recovery screen, for an update
/// that stopped partway, is such a window too (<see cref="Ask"/>). In any of them, A, B, C typed in a row copy the start's
/// log for the player to send us (<see cref="MCStartLog"/>). On Linux, which has no installer, the window wears the shared
/// installer's look instead (<see cref="MCWindowOptions::Painted"/>, MCFirstStartPainting.h).
/// </summary>
namespace MCFirstStart
{
    /// <summary>The work's progress, as the window shows it (update/MCUpdateWork.h).</summary>
    using MCProgress = MCUpdateWork::MCProgress;
    using MCFailure = MCUpdateWork::MCFailure;

    /// <summary>
    /// The work shown: it reports to the progress and stops when asked (its transfer cancelled: the window waits for
    /// it to end).
    /// </summary>
    using MCWork = std::function<std::expected<void, MCFailure>(MCProgress& progress, std::stop_token stop)>;

    /// <summary>The window's title bar: the game's name.</summary>
    constexpr std::string_view WindowTitle = "MechCommander Redux HD";

    /// <summary>The heading of a download that failed (<see cref="RunAsking"/>), and its buttons.</summary>
    constexpr std::string_view ProblemHeading = "THE DOWNLOAD STOPPED.";
    constexpr std::string_view TryAgainButton = "TRY AGAIN";
    constexpr std::string_view QuitButton = "QUIT";

    /// <summary>The most lines a question shows, unless it asks for more (<see cref="MCWindowOptions::MostLines"/>).</summary>
    constexpr size_t MostLines = 12;

    /// <summary>
    /// The start's log, kept in memory from its making until <see cref="Stop"/> (SDL's log passed on as before, and put
    /// back then): what a first start's window copies for the player to send us (<see cref="MCCopyKeys"/>), as the game
    /// keeps no log file on Windows. Past a quarter of a megabyte its oldest lines go.
    /// </summary>
    class MCStartLog
    {
    public:
        MCStartLog();
        ~MCStartLog();
        MCStartLog(const MCStartLog&) = delete;
        MCStartLog& operator=(const MCStartLog&) = delete;

        /// <summary>Keeps no more lines, SDL's log as it was before; the lines kept stay.</summary>
        void Stop();

        /// <summary>
        /// The log as the player sends it: the game's version, the system and the machine's cores and memory, when it
        /// started (UTC), then each line kept with its seconds since then; the player's home folder written "~", so no
        /// name of theirs goes with it.
        /// </summary>
        std::string Text() const;

        /// <summary>The kept lines and how SDL's log was, behind SDL's types (MCFirstStart.cpp).</summary>
        struct MCKept;

    private:
        std::unique_ptr<MCKept> _Kept;
    };

    /// <summary>A, B, C typed in a row, no other key between: the player asking for the start's log.</summary>
    class MCCopyKeys
    {
    public:
        /// <summary>Takes a key pressed (SDL's keycode): true when it makes the three, which then start again.</summary>
        bool Pressed(uint32_t key);

    private:
        /// <summary>How many of the keys have come in turn.</summary>
        size_t _InRow = 0;
    };

    /// <summary>
    /// Port-only (Redux HD): the one window several questions and a download show in, one after another
    /// (<see cref="MCWindowOptions::Kept"/>): opened by the first of them, and left open until this goes or
    /// <see cref="Close"/>, which comes before the game's own window and SDL_Quit.
    /// </summary>
    class MCKeptWindow
    {
    public:
        MCKeptWindow();
        ~MCKeptWindow();
        MCKeptWindow(const MCKeptWindow&) = delete;
        MCKeptWindow& operator=(const MCKeptWindow&) = delete;

        void Close();

        /// <summary>The window, behind SDL's types (MCFirstStart.cpp).</summary>
        struct MCHeld;
        MCHeld& Held() const { return *_Held; }

    private:
        std::unique_ptr<MCHeld> _Held;
    };

    /// <summary>How the window is made (the tests': hidden, its last frame saved).</summary>
    struct MCWindowOptions
    {
        bool Hidden = false;
        /// <summary>Where the window's last frame is saved, as a BMP (empty: nowhere).</summary>
        std::filesystem::path Shot;
        /// <summary>The button <see cref="Ask"/> takes as pressed once its window is drawn (the tests').</summary>
        std::optional<size_t> Answer;
        /// <summary>The log A, B, C copy to the clipboard (none: nothing is copied).</summary>
        MCOptionalRef<const MCStartLog> Log;
        /// <summary>The most lines <see cref="Ask"/>'s text shows (<see cref="Wrapped"/>).</summary>
        size_t MostLines = MCFirstStart::MostLines;
        /// <summary>
        /// Port-only (Redux HD): the shared installer's look (MCFirstStartPainting.h), Linux's; else, or where it can't be
        /// made (logged), the plain one.
        /// </summary>
        bool Painted = false;
        /// <summary>The painted look's pixels a unit (the tests'; none: the screen's scale).</summary>
        std::optional<float> Scale;
        /// <summary>The window to show in, kept open for the next (none: a window of its own, closed after).</summary>
        MCOptionalRef<MCKeptWindow> Kept;
    };

    /// <summary>
    /// The line under the heading: what's going on before the bytes are known, or while the files already here are
    /// looked at ("LOOKING AT WHAT'S NEEDED."), while what an earlier start left is checked ("CHECKING WHAT'S ALREADY
    /// DOWNLOADED."), or how much is in ("1.2 GB OF 6.5 GB"); "STOPPING." once the window is closed. In capitals, as the
    /// plain look letters its words; the sentences themselves are <see cref="AmountSentence"/>'s.
    /// </summary>
    std::string AmountLine(const MCUpdateWork::MCProgressReport& report, bool stopping);
    std::string AmountSentence(const MCUpdateWork::MCProgressReport& report, bool stopping);

    /// <summary>
    /// What the window says when the work failed (<see cref="RunAsking"/>): what's wrong, in plain words, by its kind
    /// (the detail goes to the log), and the step to take. In capitals, as the plain look letters its words; the
    /// sentences themselves are <see cref="ProblemSentence"/>'s.
    /// </summary>
    std::string ProblemText(const MCFailure& failure);
    std::string ProblemSentence(const MCFailure& failure);

    /// <summary>
    /// <paramref name="sentence"/> as the window <paramref name="options"/> make says it: in capitals (its ASCII letters),
    /// or in the painted look as written, its first letter a capital and each sentence on a line of its own.
    /// </summary>
    std::string Said(std::string sentence, const MCWindowOptions& options);

    /// <summary>
    /// Runs <paramref name="work"/> on a thread of its own while a window shows <paramref name="heading"/> and its
    /// progress, until it ends. Closing the window (or the system asking the game to quit) asks the work to stop, and
    /// waits for it.
    /// </summary>
    /// <returns>True when the work was done, false when the player closed the window, or what failed.</returns>
    std::expected<bool, MCFailure> Run(std::string_view heading, MCWork work, const MCWindowOptions& options = {});

    /// <summary>A way on when the work failed, besides trying again: its button, between TRY AGAIN and QUIT.</summary>
    struct MCWayOn
    {
        std::string_view Button;
        /// <summary>Whether it helps with <paramref name="failure"/>: its button shows only then.</summary>
        std::function<bool(const MCFailure& failure)> Helps;
        /// <summary>Its button was pressed: what it changes before the work runs again.</summary>
        std::function<void()> Take;
    };

    /// <summary>
    /// Runs <paramref name="work"/> as <see cref="Run"/> does; when it fails, the same window says what's wrong
    /// (<see cref="ProblemText"/>, the failure logged) over TRY AGAIN and QUIT, and TRY AGAIN runs the work again in it,
    /// carrying on from what the work left; so does <paramref name="wayOn"/>'s button, once taken.
    /// </summary>
    /// <returns>
    /// Whether the work was done: false when the player closed the window or chose QUIT; or why the window can't open.
    /// </returns>
    std::expected<bool, std::string> RunAsking(std::string_view heading, const MCWork& work,
                                               const MCWindowOptions& options = {},
                                               MCOptionalRef<const MCWayOn> wayOn = std::nullopt);

    /// <summary>
    /// <paramref name="text"/> as <see cref="Ask"/> shows it: lines of at most <paramref name="width"/> letters, broken
    /// between words (a word too long for a line, within it), each '\n' starting a line. Past <paramref name="mostLines"/>
    /// the last paragraph (the step to take) still shows whole and the text before it is cut short, ending "...".
    /// </summary>
    std::vector<std::string> Wrapped(std::string_view text, size_t width, size_t mostLines = MostLines);

    /// <summary>
    /// Shows <paramref name="heading"/> and <paramref name="text"/>, wrapped, over a row of <paramref name="buttons"/> (more
    /// rows when one can't hold them), and waits for the player to press one: by the mouse, or the arrows and Enter
    /// (Escape presses the last).
    /// </summary>
    /// <returns>The button pressed; none when the window is closed, or can't open (logged).</returns>
    std::optional<size_t> Ask(std::string_view heading, std::string_view text,
                              std::span<const std::string_view> buttons, const MCWindowOptions& options = {});

    /// <summary>As <see cref="Ask"/>, for a caller that must tell a question closed from one that couldn't be asked.</summary>
    /// <returns>The button pressed, none when the window is closed; or why the question can't be shown (logged too).</returns>
    std::expected<std::optional<size_t>, std::string> TryAsk(std::string_view heading, std::string_view text,
                                                             std::span<const std::string_view> buttons,
                                                             const MCWindowOptions& options = {});
}
