#include "stdafx.h"
#include "MCFirstStart.h"
#include "MCFirstStartPainting.h"
#include "MCTelemetryBackend.h"
#include "MCVersion.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSdlHandle.h"

#include <array>
#include <cctype>
#include <deque>
#include <mutex>

namespace
{
    /// <summary>
    /// The window's size in points (36 letters a line); it's drawn at twice that scale, the built-in text's letters 16
    /// points tall.
    /// </summary>
    constexpr int WindowWidth = 640;
    constexpr int WindowHeight = 176;
    constexpr float DrawingScale = 2.0f;

    /// <summary>Where the lines and the bar go, in the drawing's units (the window's points halved).</summary>
    constexpr float Margin = 14.0f;
    constexpr float HeadingTop = 14.0f;
    constexpr float AmountTop = 30.0f;
    constexpr float BarTop = 48.0f;
    constexpr float BarHeight = 10.0f;
    /// <summary>The speed and time left, under the bar; or that a file is tried again.</summary>
    constexpr float RateTop = 66.0f;

    /// <summary>
    /// What the line under the heading says before the bytes are known and while the files already here are looked at,
    /// while what's here is checked, and once closed.
    /// </summary>
    constexpr std::string_view LookingText = "Looking at what's needed.";
    constexpr std::string_view CheckingText = "Checking what's already downloaded.";
    constexpr std::string_view StoppingText = "Stopping.";

    /// <summary>The line under the bar while a file is tried again.</summary>
    constexpr std::string_view RetryingText = "Trying the download server again.";

    /// <summary>The heading for a moment once the start's log is copied (A, B, C typed).</summary>
    constexpr std::string_view LogCopiedText = "LOG COPIED.";
    constexpr std::chrono::seconds LogCopiedFor{2};

    /// <summary>The keys typed in a row that copy the log, the most of it kept, and its home folder's stand-in.</summary>
    constexpr std::array<SDL_Keycode, 3> CopyKeys = {SDLK_A, SDLK_B, SDLK_C};
    constexpr size_t MostLogBytes = 256 * 1024;
    constexpr std::string_view HomeShown = "~";

    /// <summary>
    /// What a failed download's window says, by the failure's kind (MCFirstStart::ProblemSentence); the host out of
    /// reach, by why: offline, a firewall here, the proxy, the network between.
    /// </summary>
    constexpr std::string_view OfflineText =
        "This computer isn't connected to the internet. Connect it, then try again.";
    constexpr std::string_view RefusedText = "A firewall is blocking the game. Allow it, then try again.";
#ifdef __linux__
    constexpr std::string_view ProxyText = "This computer's proxy isn't answering. Check it, then try again.";
#else
    constexpr std::string_view ProxyText = "The proxy set in Windows isn't answering. Check it, then try again.";
#endif
    constexpr std::string_view NetworkText = "This network isn't letting the game through. Try another, or try again.";
    constexpr std::string_view DiskFullText =
        "Not enough disk space: the download needs {} more. Free some up, then try again.";
#ifdef __linux__
    // It has no installer.
    constexpr std::string_view NewerProgramText =
        "This version of MechCommander Redux HD is too old for the game's files. Download the newest version.";
#else
    constexpr std::string_view NewerProgramText =
        "This version of MechCommander Redux HD is too old for the game's files. Download the newest installer.";
#endif
    constexpr std::string_view OtherText = "Something went wrong. Try again, or quit and start the game later.";

    /// <summary>The question's lines and buttons (<see cref="MCFirstStart::Ask"/>), in the drawing's units.</summary>
    constexpr float TextTop = AmountTop;
    constexpr float LineHeight = 12.0f;
    constexpr float ButtonsGap = 10.0f;
    constexpr float ButtonPadding = 6.0f;
    constexpr float ButtonHeight = 16.0f;
    constexpr float ButtonSpacing = 8.0f;
    constexpr float LetterWidth = static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE);
    constexpr std::string_view CutShort = "...";

    /// <summary>How often the window is drawn while the work goes on.</summary>
    constexpr int32_t FrameMilliseconds = 50;

    /// <summary>
    /// While nothing can be measured (the server contacted, a file tried again before any bytes are known), a block this
    /// share of the bar's width goes from one end to the other and back in <see cref="SweepMilliseconds"/>.
    /// </summary>
    constexpr float SweepShare = 0.25f;
    constexpr uint64_t SweepMilliseconds = 2400;

    /// <summary>
    /// How long a closed window draws itself STOPPING while the work stops (its transfer cancelled, it ends at once);
    /// past this it just waits for it (the next start resumes the download).
    /// </summary>
    constexpr std::chrono::seconds StopWait{1};

#ifdef __linux__
    /// <summary>The AppImage's icon, from the programs' folder.</summary>
    constexpr std::string_view IconFile = "../share/icons/hicolor/256x256/apps/MCRedux.png";
#endif

    struct MCColor
    {
        uint8_t Red = 0;
        uint8_t Green = 0;
        uint8_t Blue = 0;
    };

    /// <summary>The menus' look: amber on near black.</summary>
    constexpr MCColor Background{16, 16, 16};
    constexpr MCColor Amber{232, 168, 48};
    constexpr MCColor BarEdge{120, 88, 32};

    void SetColor(SDL_Renderer* renderer, MCColor color)
    {
        SDL_SetRenderDrawColor(renderer, color.Red, color.Green, color.Blue, SDL_ALPHA_OPAQUE);
    }

    /// <summary>Shows the frame drawn, saved to <paramref name="shot"/> first when given.</summary>
    void Present(SDL_Renderer& renderer, const std::filesystem::path& shot)
    {
        if (!shot.empty())
        {
            // Read before the frame is shown, as SDL asks.
            if (SDL_Surface* frame = SDL_RenderReadPixels(&renderer, nullptr); frame != nullptr)
            {
                if (!SDL_SaveBMP(frame, MCFileSystem::ToUtf8(shot).c_str()))
                {
                    SDL_Log("First start: the window's frame isn't saved: %s", SDL_GetError());
                }

                SDL_DestroySurface(frame);
            }
        }

        SDL_RenderPresent(&renderer);
    }

    /// <summary>The drawing's width between its margins.</summary>
    constexpr float DrawingWidth = static_cast<float>(WindowWidth) / DrawingScale - 2 * Margin;

    /// <summary>The letters a line of the drawing holds between its margins.</summary>
    size_t LineLetters()
    {
        return static_cast<size_t>(DrawingWidth / LetterWidth);
    }

    /// <summary>An ASCII letter's capital, anything else as it is.</summary>
    char Capital(char letter)
    {
        return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
    }

    /// <summary><paramref name="text"/> in capitals, as the plain look (and 1998's menus) letter their words.</summary>
    std::string Lettered(std::string text)
    {
        std::ranges::transform(text, text.begin(), Capital);
        return text;
    }

    /// <summary>A line cut short to <paramref name="width"/> letters, ending "...".</summary>
    void CutLine(std::string& line, size_t width)
    {
        line.resize(std::min(line.size(), width - CutShort.size()));
        line += CutShort;
    }

    /// <summary>A button of the question: its place, in the drawing's units, and its word.</summary>
    struct MCButton
    {
        SDL_FRect Area{};
        std::string_view Label;
    };

    /// <summary>
    /// The buttons in a row from the left margin, at <paramref name="top"/>; one that doesn't fit begins the next row, and a
    /// word longer than a row is cut.
    /// </summary>
    std::vector<MCButton> LaidOut(std::span<const std::string_view> labels, float top)
    {
        constexpr auto MostLetters = static_cast<size_t>((DrawingWidth - 2 * ButtonPadding) / LetterWidth);
        std::vector<MCButton> buttons;
        float left = Margin;

        for (const std::string_view whole : labels)
        {
            const std::string_view label = whole.substr(0, MostLetters);
            const float width = static_cast<float>(label.size()) * LetterWidth + 2 * ButtonPadding;

            if (left > Margin && left + width > Margin + DrawingWidth)
            {
                left = Margin;
                top += ButtonHeight + ButtonSpacing;
            }

            buttons.push_back({{left, top, width, ButtonHeight}, label});
            left += width + ButtonSpacing;
        }

        return buttons;
    }

    /// <summary>The button of <paramref name="buttons"/>' places at the window's point (in its points), if any.</summary>
    std::optional<size_t> ButtonAt(const std::vector<SDL_FRect>& buttons, float x, float y)
    {
        const SDL_FPoint point{x, y};

        for (size_t i = 0; i < buttons.size(); ++i)
        {
            if (SDL_PointInRectFloat(&point, &buttons[i]))
            {
                return i;
            }
        }

        return std::nullopt;
    }

    /// <summary>Draws the question: the heading, its lines, and the buttons, <paramref name="lit"/> filled.</summary>
    void DrawPlainQuestion(SDL_Renderer* renderer, std::string_view heading, const std::vector<std::string>& lines,
                           const std::vector<MCButton>& buttons, size_t lit)
    {
        SetColor(renderer, Background);
        SDL_RenderClear(renderer);
        SetColor(renderer, Amber);
        SDL_RenderDebugText(renderer, Margin, HeadingTop, std::string(heading).c_str());

        for (size_t i = 0; i < lines.size(); ++i)
        {
            SDL_RenderDebugText(renderer, Margin, TextTop + static_cast<float>(i) * LineHeight, lines[i].c_str());
        }

        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const SDL_FRect& area = buttons[i].Area;
            SetColor(renderer, Amber);

            if (i == lit)
            {
                SDL_RenderFillRect(renderer, &area);
                SetColor(renderer, Background);
            }
            else
            {
                SDL_RenderRect(renderer, &area);
            }

            SDL_RenderDebugText(renderer, area.x + ButtonPadding, area.y + (ButtonHeight - LetterWidth) / 2,
                                std::string(buttons[i].Label).c_str());
        }
    }

    /// <summary>The progress's report, whether a file is tried again and the speed measured, as the window draws them.</summary>
    struct MCShown
    {
        MCUpdateWork::MCProgressReport Report;
        bool Retrying = false;
        const MCUpdateWork::MCRate& Rate;
        bool Stopping = false;
    };

    /// <summary>
    /// The bar's filled part, as shares of its width (where it starts, how long it is): the share in hand; or, with
    /// nothing to measure yet (no bytes known, not stopping), a block going to and fro, so the window is plainly at work.
    /// </summary>
    std::pair<float, float> FilledBar(const MCShown& shown)
    {
        const uint64_t received = shown.Report.Received;
        const uint64_t expected = shown.Report.Expected;

        if (expected == 0 && !shown.Stopping)
        {
            // From 0 to 1 and back, by the clock.
            const uint64_t at = SDL_GetTicks() % SweepMilliseconds;
            const float half = static_cast<float>(SweepMilliseconds) / 2;
            const float place =
                at < SweepMilliseconds / 2 ? static_cast<float>(at) / half : 2 - static_cast<float>(at) / half;
            return {(1 - SweepShare) * place, SweepShare};
        }

        const double share =
            expected > 0 ? std::min(1.0, static_cast<double>(received) / static_cast<double>(expected)) : 0.0;
        return {0.0f, static_cast<float>(share)};
    }

    /// <summary>
    /// What the window shows of the progress, under <paramref name="heading"/>: the amount (or what's going on), the bar,
    /// and under it that a file is tried again or, while bytes are to come, the speed and time left (not while checking or
    /// stopping).
    /// </summary>
    MCFirstStartLook::MCProgressShown ProgressShown(std::string_view heading, const MCShown& shown,
                                                    const MCFirstStart::MCWindowOptions& options)
    {
        const auto& [received, expected, checking, planning] = shown.Report;
        const auto [from, share] = FilledBar(shown);
        std::string under;

        if (shown.Retrying && !shown.Stopping)
        {
            under = MCFirstStart::Said(std::string(RetryingText), options);
        }

        // Once all is in (the files flushed, the update armed), there's no speed to tell.
        else if (!shown.Stopping && !checking && !planning && received < expected)
        {
            under = shown.Rate.Text();
        }

        return {.Heading = heading,
                .Amount = MCFirstStart::Said(MCFirstStart::AmountSentence(shown.Report, shown.Stopping), options),
                .Under = std::move(under),
                .From = from,
                .Share = share};
    }

    /// <summary>Draws the progress in the plain look.</summary>
    void DrawPlainProgress(SDL_Renderer* renderer, const MCFirstStartLook::MCProgressShown& shown)
    {
        SetColor(renderer, Background);
        SDL_RenderClear(renderer);
        SetColor(renderer, Amber);
        SDL_RenderDebugText(renderer, Margin, HeadingTop, std::string(shown.Heading).c_str());
        SDL_RenderDebugText(renderer, Margin, AmountTop, shown.Amount.c_str());
        SDL_RenderDebugText(renderer, Margin, RateTop, shown.Under.c_str());
        const SDL_FRect filled{Margin + DrawingWidth * shown.From, BarTop, DrawingWidth * shown.Share, BarHeight};
        SDL_RenderFillRect(renderer, &filled);
        SetColor(renderer, BarEdge);
        const SDL_FRect edge{Margin, BarTop, DrawingWidth, BarHeight};
        SDL_RenderRect(renderer, &edge);
    }

    /// <summary>A question laid out: its lines, its buttons, and the window's height for them, in points.</summary>
    struct MCQuestion
    {
        std::vector<std::string> Lines;
        std::vector<MCButton> Buttons;
        int Height = 0;
    };

    MCQuestion LaidOutQuestion(std::string_view text, std::span<const std::string_view> buttons, size_t mostLines)
    {
        MCQuestion question{.Lines = MCFirstStart::Wrapped(text, LineLetters(), mostLines)};
        const float buttonsTop = TextTop + static_cast<float>(question.Lines.size()) * LineHeight + ButtonsGap;
        question.Buttons = LaidOut(buttons, buttonsTop);
        const float lastTop = question.Buttons.empty() ? buttonsTop : question.Buttons.back().Area.y;
        question.Height = static_cast<int>((lastTop + ButtonHeight + Margin) * DrawingScale);
        return question;
    }

    /// <summary>The plain look: SDL's own letters, twice their size, in amber on near black.</summary>
    class MCPlainLook final : public MCFirstStartLook
    {
    public:
        /// <summary>Draws with <paramref name="renderer"/> on <paramref name="window"/>, both of which outlive it.</summary>
        MCPlainLook(SDL_Window& window, SDL_Renderer& renderer) : _Window(window), _Renderer(renderer)
        {
            const float scale = DrawingScale * SDL_GetWindowPixelDensity(&window);
            SDL_SetRenderScale(&renderer, scale, scale);
        }

        void Ask(std::string_view text, std::span<const std::string_view> buttons, size_t mostLines) override
        {
            _Question = LaidOutQuestion(text, buttons, mostLines);
            SetHeight(_Question.Height);
        }

        void DrawQuestion(std::string_view heading, size_t lit) override
        {
            DrawPlainQuestion(&_Renderer, heading, _Question.Lines, _Question.Buttons, lit);
        }

        std::vector<SDL_FRect> Buttons() const override
        {
            std::vector<SDL_FRect> places;

            // The drawing's scale is DrawingScale times the window's pixel density, so it's DrawingScale of its points.
            for (const MCButton& button : _Question.Buttons)
            {
                places.push_back({button.Area.x * DrawingScale, button.Area.y * DrawingScale,
                                  button.Area.w * DrawingScale, button.Area.h * DrawingScale});
            }

            return places;
        }

        void ShowProgress() override { SetHeight(WindowHeight); }
        void DrawProgress(const MCProgressShown& shown) override { DrawPlainProgress(&_Renderer, shown); }

    private:
        /// <summary>Makes the window <paramref name="height"/> points tall (a question's, or the progress's).</summary>
        void SetHeight(int height)
        {
            if (!SDL_SetWindowSize(&_Window, WindowWidth, height))
            {
                SDL_Log("First start: the window can't be made %d points tall: %s", height, SDL_GetError());
            }
        }

        SDL_Window& _Window;
        SDL_Renderer& _Renderer;
        MCQuestion _Question;
    };

    /// <summary>
    /// Linux: the game's icon on <paramref name="window"/>, from the AppImage's own folders (src/linux/appimage.sh): no
    /// desktop knows it there. A build's folder has none.
    /// </summary>
    void SetIcon([[maybe_unused]] SDL_Window& window)
    {
#ifdef __linux__
        const char* const programs = SDL_GetBasePath();
        const std::string file = std::format("{}{}", programs != nullptr ? programs : "", IconFile);
        const MCSdlHandle<SDL_Surface> icon(SDL_LoadPNG(file.c_str()));

        if (icon == nullptr || !SDL_SetWindowIcon(&window, icon.get()))
        {
            SDL_Log("First start: the window has no icon of the game's: %s", SDL_GetError());
        }
#endif
    }

    /// <summary>The window and its renderer, closed as it goes.</summary>
    class MCOpenWindow
    {
        /// <summary>Only <see cref="Open"/> makes one.</summary>
        struct Key
        {
            explicit Key() = default;
        };

    public:
        /// <summary>
        /// A window of the width every one has, <paramref name="height"/> points tall in the plain look; or why it can't
        /// open.
        /// </summary>
        static std::expected<std::shared_ptr<MCOpenWindow>, std::string> Open(
            int height, const MCFirstStart::MCWindowOptions& options)
        {
            const bool hidden = options.Hidden;
            // The painted one shows itself once it's laid out, at its size.
            const SDL_WindowFlags flags =
                SDL_WINDOW_HIGH_PIXEL_DENSITY | (hidden || options.Painted ? SDL_WINDOW_HIDDEN : 0);
            SDL_Window* window = nullptr;
            SDL_Renderer* renderer = nullptr;

            if (!SDL_CreateWindowAndRenderer(std::string(MCFirstStart::WindowTitle).c_str(), WindowWidth, height, flags,
                                             &window, &renderer))
            {
                return std::unexpected(std::format("its window can't open ({})", SDL_GetError()));
            }

            auto open = std::make_shared<MCOpenWindow>(Key{}, MCSdlHandle<SDL_Window>(window),
                                                       MCSdlHandle<SDL_Renderer>(renderer));

            if (options.Painted)
            {
                SetIcon(*window);

                if (auto painting = MCFirstStartPainting::Make(*window, *renderer, hidden, options.Scale))
                {
                    open->_Look = std::move(*painting);
                    return open;
                }
                else
                {
                    SDL_Log("First start: the painted window can't be made (%s): the plain one shows",
                            painting.error().c_str());
                }

                if (!hidden && !SDL_ShowWindow(window))
                {
                    return std::unexpected(std::format("its window can't be shown ({})", SDL_GetError()));
                }
            }

            open->_Look = std::make_unique<MCPlainLook>(*window, *renderer);

            // In front of the window the player started it from (the setup's, Explorer's), not behind it.
            if (!hidden && !SDL_RaiseWindow(window))
            {
                SDL_Log("First start: the window can't be brought to the front: %s", SDL_GetError());
            }

            return open;
        }

        /// <summary>Takes <paramref name="window"/> and <paramref name="renderer"/> (Open's).</summary>
        MCOpenWindow(Key, MCSdlHandle<SDL_Window> window, MCSdlHandle<SDL_Renderer> renderer)
            : _Window(std::move(window)), _Renderer(std::move(renderer))
        {
        }

        MCOpenWindow(const MCOpenWindow&) = delete;
        MCOpenWindow& operator=(const MCOpenWindow&) = delete;

        /// <summary>The window.</summary>
        SDL_Window& Window() const { return *_Window; }
        /// <summary>The window's renderer.</summary>
        SDL_Renderer& Renderer() const { return *_Renderer; }
        /// <summary>How it looks.</summary>
        MCFirstStartLook& Look() const { return *_Look; }

    private:
        /// <summary>The window, its renderer (destroyed first, as it was made after it), and what draws with it.</summary>
        MCSdlHandle<SDL_Window> _Window;
        MCSdlHandle<SDL_Renderer> _Renderer;
        std::unique_ptr<MCFirstStartLook> _Look;
    };

    /// <summary>
    /// The speed's next sample: only bytes downloaded count, so the samples start again while the work looks at what's
    /// needed or checks what's here.
    /// </summary>
    void Sample(MCUpdateWork::MCRate& rate, const MCUpdateWork::MCProgressReport& report,
                const MCFirstStart::MCProgress& progress)
    {
        if (report.Checking || report.Planning || report.Expected == 0)
        {
            rate.Reset();
            return;
        }

        rate.Add(std::chrono::steady_clock::now(), progress.Network(),
                 report.Expected - std::min(report.Received, report.Expected));
    }

    /// <summary>
    /// The start's log in <paramref name="options"/> copied to the clipboard, the player having asked for it (A, B, C
    /// typed): whether it was.
    /// </summary>
    bool CopyLog(const MCFirstStart::MCWindowOptions& options)
    {
        if (!options.Log)
        {
            SDL_Log("First start: the log was asked for, but none is kept");
            return false;
        }

        const std::string text = options.Log->get().Text();

        if (!SDL_SetClipboardText(text.c_str()))
        {
            SDL_Log("First start: the log can't be copied: %s", SDL_GetError());
            return false;
        }

        SDL_Log("First start: the log was copied (%zu bytes)", text.size());
        return true;
    }

    /// <summary>
    /// The window's heading at <paramref name="now"/>: <paramref name="heading"/>, or for a moment once the log is
    /// copied (until <paramref name="copiedUntil"/>), that it was.
    /// </summary>
    std::string_view HeadingShown(std::string_view heading, std::chrono::steady_clock::time_point copiedUntil,
                                  std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now())
    {
        return now < copiedUntil ? LogCopiedText : heading;
    }

    /// <summary><see cref="MCFirstStart::Run"/> in a window open already.</summary>
    std::expected<bool, MCFirstStart::MCFailure> RunIn(MCOpenWindow& window, std::string_view heading,
                                                       MCFirstStart::MCWork work,
                                                       const MCFirstStart::MCWindowOptions& options)
    {
        MCFirstStartLook& look = window.Look();
        look.ShowProgress();
        MCUpdateWork::MCWork<void, MCFirstStart::MCFailure> running(
            std::string(heading), [work = std::move(work)](MCUpdateWork::MCContext& context)
            { return work(context.Progress, context.Stop); });
        bool closed = false;
        std::chrono::steady_clock::time_point stopBy;
        MCUpdateWork::MCRate rate;
        MCFirstStart::MCCopyKeys copyKeys;
        std::chrono::steady_clock::time_point copiedUntil;

        while (!running.Finished())
        {
            SDL_Event event;

            while (SDL_PollEvent(&event))
            {
                if ((event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) && !closed)
                {
                    SDL_Log("First start: the window was closed; the download stops");
                    closed = true;
                    stopBy = std::chrono::steady_clock::now() + StopWait;
                    running.Stop();
                }
                else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && copyKeys.Pressed(event.key.key) &&
                         CopyLog(options))
                {
                    copiedUntil = std::chrono::steady_clock::now() + LogCopiedFor;
                }
            }

            if (closed && std::chrono::steady_clock::now() >= stopBy)
            {
                break;
            }

            const MCUpdateWork::MCProgressReport report = running.Progress().Report();
            Sample(rate, report, running.Progress());
            look.DrawProgress(ProgressShown(
                HeadingShown(heading, copiedUntil),
                {.Report = report, .Retrying = running.Progress().Retrying(), .Rate = rate, .Stopping = closed},
                options));
            Present(window.Renderer(), {});
            SDL_WaitEventTimeout(nullptr, FrameMilliseconds);
        }

        look.DrawProgress(ProgressShown(heading,
                                        {.Report = running.Progress().Report(),
                                         .Retrying = running.Progress().Retrying(),
                                         .Rate = rate,
                                         .Stopping = closed && !running.Finished()},
                                        options));
        Present(window.Renderer(), options.Shot);

        if (closed && !running.Finished())
        {
            SDL_Log("First start: the download is still stopping; the game waits for it (the next start resumes it)");
        }

        if (std::expected<void, MCFirstStart::MCFailure> result = running.Join(); !result)
        {
            if (closed)
            {
                SDL_Log("First start: the work stopped: %s", result.error().Reason.c_str());
                return false;
            }

            return std::unexpected(std::move(result.error()));
        }

        return true;
    }
}

struct MCFirstStart::MCKeptWindow::MCHeld
{
    std::shared_ptr<MCOpenWindow> Window;
};

MCFirstStart::MCKeptWindow::MCKeptWindow() : _Held(std::make_unique<MCHeld>())
{
}

MCFirstStart::MCKeptWindow::~MCKeptWindow() = default;

void MCFirstStart::MCKeptWindow::Close()
{
    _Held->Window.reset();
}

namespace
{
    /// <summary>
    /// The window <paramref name="options"/> ask for: the one kept, when it's open already; else one opened now, kept or
    /// not, <paramref name="height"/> points tall in the plain look. Or why it can't open.
    /// </summary>
    std::expected<std::shared_ptr<MCOpenWindow>, std::string> WindowFor(const MCFirstStart::MCWindowOptions& options,
                                                                        int height)
    {
        if (!options.Kept)
        {
            return MCOpenWindow::Open(height, options);
        }

        std::shared_ptr<MCOpenWindow>& kept = options.Kept->get().Held().Window;

        if (kept == nullptr)
        {
            auto open = MCOpenWindow::Open(height, options);

            if (!open)
            {
                return open;
            }

            kept = std::move(*open);
        }

        return kept;
    }
}

std::string MCFirstStart::AmountLine(const MCUpdateWork::MCProgressReport& report, bool stopping)
{
    return Lettered(AmountSentence(report, stopping));
}

std::string MCFirstStart::AmountSentence(const MCUpdateWork::MCProgressReport& report, bool stopping)
{
    if (stopping)
    {
        return std::string(StoppingText);
    }

    if (report.Expected == 0 || report.Planning)
    {
        return std::string(LookingText);
    }

    if (report.Checking)
    {
        return std::string(CheckingText);
    }

    return std::format("{} of {}", MCUpdateWork::SizeText(report.Received), MCUpdateWork::SizeText(report.Expected));
}

std::string MCFirstStart::Said(std::string sentence, const MCWindowOptions& options)
{
    if (!options.Painted)
    {
        return Lettered(std::move(sentence));
    }

    // Each sentence on a line of its own, as the installer's.
    constexpr std::string_view Next = ". ";

    for (size_t end = sentence.find(Next); end != std::string::npos; end = sentence.find(Next, end + 1))
    {
        sentence[end + 1] = '\n';
    }

    if (!sentence.empty())
    {
        sentence.front() = Capital(sentence.front());
    }

    return sentence;
}

std::string MCFirstStart::ProblemText(const MCFailure& failure)
{
    return Lettered(ProblemSentence(failure));
}

std::string MCFirstStart::ProblemSentence(const MCFailure& failure)
{
    using MCUpdateWork::MCFailureKind;

    switch (failure.Kind)
    {
        case MCFailureKind::Unreachable:
        {
            switch (failure.Why)
            {
                case MCHttpSource::MCUnreached::Offline:
                    return std::string(OfflineText);
                case MCHttpSource::MCUnreached::Refused:
                    return std::string(RefusedText);
                case MCHttpSource::MCUnreached::Proxy:
                    return std::string(ProxyText);
                case MCHttpSource::MCUnreached::Network:
                    break;
            }

            return std::string(NetworkText);
        }
        case MCFailureKind::DiskFull:
            return std::format(DiskFullText, MCUpdateWork::SizeText(failure.BytesShort));
        case MCFailureKind::NewerProgram:
            return std::string(NewerProgramText);
        case MCFailureKind::Damaged:
        case MCFailureKind::Other:
            break;
    }

    return std::string(OtherText);
}

std::expected<bool, MCFirstStart::MCFailure> MCFirstStart::Run(std::string_view heading, MCWork work,
                                                               const MCWindowOptions& options)
{
    const auto open = WindowFor(options, WindowHeight);

    if (!open)
    {
        return std::unexpected(MCFailure{.Reason = open.error()});
    }

    return RunIn(**open, heading, std::move(work), options);
}

std::vector<std::string> MCFirstStart::Wrapped(std::string_view text, size_t width, size_t mostLines)
{
    std::vector<std::string> lines;
    // Where the last paragraph's lines begin.
    size_t lastStart = 0;

    for (const auto paragraph : std::views::split(text, '\n'))
    {
        lastStart = lines.size();
        std::string line;

        for (const auto part : std::views::split(std::string_view(paragraph), ' '))
        {
            std::string_view word(part);

            if (word.empty())
            {
                continue;
            }

            if (!line.empty() && line.size() + 1 + word.size() > width)
            {
                lines.push_back(std::move(line));
                line.clear();
            }

            while (word.size() > width)
            {
                if (!line.empty())
                {
                    lines.push_back(std::move(line));
                    line.clear();
                }

                lines.emplace_back(word.substr(0, width));
                word.remove_prefix(width);
            }

            if (!line.empty())
            {
                line += ' ';
            }

            line += word;
        }

        lines.push_back(std::move(line));
    }

    if (lines.size() <= mostLines)
    {
        return lines;
    }

    // The last paragraph (the step to take) shows whole, after a blank line when it has one; the text before it is cut.
    const size_t last = lines.size() - lastStart;
    const size_t blank = lastStart > 0 && lines[lastStart - 1].empty() ? 1 : 0;

    if (last + blank < mostLines)
    {
        const size_t before = mostLines - last - blank;
        std::vector<std::string> shown(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(before));
        CutLine(shown.back(), width);
        shown.insert(shown.end(), lines.begin() + static_cast<std::ptrdiff_t>(lastStart - blank), lines.end());
        return shown;
    }

    lines.resize(mostLines);
    CutLine(lines.back(), width);
    return lines;
}

namespace
{
    /// <summary><see cref="MCFirstStart::TryAsk"/> in a window open already, made the question's height.</summary>
    std::expected<std::optional<size_t>, std::string> AskIn(MCOpenWindow& window, std::string_view heading,
                                                            std::string_view text,
                                                            std::span<const std::string_view> buttons,
                                                            const MCFirstStart::MCWindowOptions& options)
    {
        MCFirstStartLook& look = window.Look();
        look.Ask(text, buttons, options.MostLines);
        SDL_RaiseWindow(&window.Window());

        // Pressed while something else was in front of the window kept (the folder dialog): no answer to this question.
        if (options.Kept)
        {
            SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_WHEEL);
        }

        size_t lit = 0;
        // The button the mouse went down on: one pressed is one let go on where it went down.
        std::optional<size_t> pressedOn;
        MCFirstStart::MCCopyKeys copyKeys;
        std::chrono::steady_clock::time_point copiedUntil;

        if (options.Answer)
        {
            look.DrawQuestion(heading, *options.Answer);
            Present(window.Renderer(), options.Shot);
            return *options.Answer < buttons.size() ? options.Answer : std::nullopt;
        }

        for (;;)
        {
            // The heading drawn and the wait that follows go by the same moment, so LOG COPIED never outstays it.
            const auto now = std::chrono::steady_clock::now();
            look.DrawQuestion(HeadingShown(heading, copiedUntil, now), lit);
            Present(window.Renderer(), {});
            // Where they are as drawn: the window may have changed.
            const std::vector<SDL_FRect> laidOut = look.Buttons();
            SDL_Event event;

            // While LOG COPIED shows, the window is drawn again once it's over, an event or not.
            if (now < copiedUntil)
            {
                const auto left = std::chrono::ceil<std::chrono::milliseconds>(copiedUntil - now);

                if (!SDL_WaitEventTimeout(&event, static_cast<int32_t>(left.count())))
                {
                    continue;
                }
            }
            else if (!SDL_WaitEvent(&event))
            {
                const std::string error = SDL_GetError();
                SDL_Log("First start: the question's window gets no events: %s", error.c_str());
                return std::unexpected(std::format("its window gets no events ({})", error));
            }

            do
            {
                switch (event.type)
                {
                    case SDL_EVENT_QUIT:
                    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                        return std::nullopt;
                    case SDL_EVENT_MOUSE_MOTION:
                    {
                        lit = ButtonAt(laidOut, event.motion.x, event.motion.y).value_or(lit);
                        break;
                    }
                    case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    {
                        if (event.button.button == SDL_BUTTON_LEFT)
                        {
                            pressedOn = ButtonAt(laidOut, event.button.x, event.button.y);
                        }

                        break;
                    }
                    case SDL_EVENT_MOUSE_BUTTON_UP:
                    {
                        if (event.button.button != SDL_BUTTON_LEFT)
                        {
                            break;
                        }

                        const std::optional<size_t> released = ButtonAt(laidOut, event.button.x, event.button.y);

                        if (released && released == pressedOn)
                        {
                            return released;
                        }

                        pressedOn.reset();
                        break;
                    }
                    case SDL_EVENT_KEY_DOWN:
                    {
                        // A key held from before the window opened (Enter, starting the game) repeats: only a press counts.
                        if (event.key.repeat)
                        {
                            break;
                        }

                        if (copyKeys.Pressed(event.key.key) && CopyLog(options))
                        {
                            copiedUntil = std::chrono::steady_clock::now() + LogCopiedFor;
                        }

                        switch (event.key.key)
                        {
                            case SDLK_LEFT:
                                lit = (lit + buttons.size() - 1) % buttons.size();
                                break;
                            case SDLK_RIGHT:
                            case SDLK_TAB:
                                lit = (lit + 1) % buttons.size();
                                break;
                            case SDLK_RETURN:
                            case SDLK_KP_ENTER:
                            case SDLK_SPACE:
                                return lit;
                            case SDLK_ESCAPE:
                                return buttons.size() - 1;
                            default:
                                break;
                        }

                        break;
                    }
                    default:
                        break;
                }
            } while (SDL_PollEvent(&event));
        }
    }
}

std::optional<size_t> MCFirstStart::Ask(std::string_view heading, std::string_view text,
                                        std::span<const std::string_view> buttons, const MCWindowOptions& options)
{
    return TryAsk(heading, text, buttons, options).value_or(std::nullopt);
}

std::expected<std::optional<size_t>, std::string> MCFirstStart::TryAsk(std::string_view heading, std::string_view text,
                                                                       std::span<const std::string_view> buttons,
                                                                       const MCWindowOptions& options)
{
    if (buttons.empty())
    {
        return std::nullopt;
    }

    const auto open = WindowFor(options, LaidOutQuestion(text, buttons, options.MostLines).Height);

    if (!open)
    {
        SDL_Log("First start: the question \"%.*s\" can't be asked: %s", static_cast<int>(heading.size()),
                heading.data(), open.error().c_str());
        return std::unexpected(open.error());
    }

    return AskIn(**open, heading, text, buttons, options);
}

std::expected<bool, std::string> MCFirstStart::RunAsking(std::string_view heading, const MCWork& work,
                                                         const MCWindowOptions& options,
                                                         MCOptionalRef<const MCWayOn> wayOn)
{
    const auto open = WindowFor(options, WindowHeight);

    if (!open)
    {
        return std::unexpected(open.error());
    }

    for (;;)
    {
        const std::expected<bool, MCFailure> done = RunIn(**open, heading, work, options);

        if (done)
        {
            return *done;
        }

        SDL_Log("First start: %s failed: %s; the window asks whether to try again", std::string(heading).c_str(),
                done.error().Reason.c_str());
        std::vector<std::string_view> buttons{TryAgainButton};

        if (wayOn && wayOn->get().Helps(done.error()))
        {
            buttons.push_back(wayOn->get().Button);
        }

        // Last, as Escape presses it.
        buttons.push_back(QuitButton);
        const std::optional<size_t> answer =
            AskIn(**open, ProblemHeading, Said(ProblemSentence(done.error()), options), buttons, options)
                .value_or(std::nullopt);

        if (!answer || buttons[*answer] == QuitButton)
        {
            SDL_Log("First start: the player quit; the next start carries on");
            return false;
        }

        if (buttons[*answer] == TryAgainButton)
        {
            SDL_Log("First start: the player tries again");
        }
        else
        {
            SDL_Log("First start: the player chose %s", std::string(buttons[*answer]).c_str());
            wayOn->get().Take();
        }
    }
}

bool MCFirstStart::MCCopyKeys::Pressed(uint32_t key)
{
    // A key out of turn starts again, at the second when it's the first.
    if (key == CopyKeys[_InRow])
    {
        ++_InRow;
    }
    else
    {
        _InRow = key == CopyKeys.front() ? 1 : 0;
    }

    if (_InRow < CopyKeys.size())
    {
        return false;
    }

    _InRow = 0;
    return true;
}

struct MCFirstStart::MCStartLog::MCKept
{
    using MCClock = std::chrono::steady_clock;

    /// <summary>SDL's log goes here: the line kept, then passed on as SDL's log was.</summary>
    static void SDLCALL Keep(void* data, int category, SDL_LogPriority priority, const char* message)
    {
        auto& kept = *static_cast<MCKept*>(data);
        const double seconds = std::chrono::duration<double>(MCClock::now() - kept.Start).count();
        std::string line = std::format("{:8.3f} {}", seconds, message);

        {
            const std::scoped_lock lock(kept.Lock);
            kept.Bytes += line.size();
            kept.Lines.push_back(std::move(line));

            while (kept.Bytes > MostLogBytes && kept.Lines.size() > 1)
            {
                kept.Bytes -= kept.Lines.front().size();
                kept.Lines.pop_front();
            }
        }

        if (kept.Before != nullptr)
        {
            kept.Before(kept.BeforeData, category, priority, message);
        }
    }

    mutable std::mutex Lock;
    std::deque<std::string> Lines;
    size_t Bytes = 0;
    SDL_LogOutputFunction Before = nullptr;
    void* BeforeData = nullptr;
    bool Keeping = false;
    MCClock::time_point Start = MCClock::now();
    std::chrono::sys_seconds Started = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    /// <summary>The player's home folder, without its last separator; empty when SDL can't say.</summary>
    std::string Home;
};

namespace
{
    /// <summary>The player's home folder as SDL gives it, without its last separator: empty when it can't say.</summary>
    std::string HomeFolder()
    {
        const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
        std::string folder = home != nullptr ? home : "";

        while (!folder.empty() && (folder.back() == '/' || folder.back() == '\\'))
        {
            folder.pop_back();
        }

        return folder;
    }

    /// <summary>
    /// <paramref name="line"/> with each <paramref name="home"/> in it written "~": its letters' case aside, and either
    /// separator for either (a path a player typed, or made of Windows' and SDL's parts, mixes them).
    /// </summary>
    std::string WithoutHome(std::string line, std::string_view home)
    {
        if (home.empty())
        {
            return line;
        }

        const auto separator = [](char c) { return c == '/' || c == '\\'; };
        const auto same = [&](char a, char b)
        {
            return (separator(a) && separator(b)) ||
                   std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        };

        for (auto at = std::ranges::search(line, home, same).begin(); at != line.end();
             at = std::ranges::search(line, home, same).begin())
        {
            line.replace(at, at + static_cast<std::ptrdiff_t>(home.size()), HomeShown);
        }

        return line;
    }
}

MCFirstStart::MCStartLog::MCStartLog() : _Kept(std::make_unique<MCKept>())
{
    _Kept->Home = HomeFolder();
    SDL_GetLogOutputFunction(&_Kept->Before, &_Kept->BeforeData);
    SDL_SetLogOutputFunction(MCKept::Keep, _Kept.get());
    _Kept->Keeping = true;
}

MCFirstStart::MCStartLog::~MCStartLog()
{
    Stop();
}

void MCFirstStart::MCStartLog::Stop()
{
    if (_Kept->Keeping)
    {
        SDL_SetLogOutputFunction(_Kept->Before, _Kept->BeforeData);
        _Kept->Keeping = false;
    }
}

std::string MCFirstStart::MCStartLog::Text() const
{
    std::string text = std::format("MechCommander Redux HD {}\n{} {}, {} cores, {} MB\nstarted {:%F %T} UTC\n",
                                   MC_VERSION_SHOWN, SDL_GetPlatform(), MCSystemVersion(), SDL_GetNumLogicalCPUCores(),
                                   SDL_GetSystemRAM(), _Kept->Started);
    const std::scoped_lock lock(_Kept->Lock);

    for (const std::string& line : _Kept->Lines)
    {
        text += WithoutHome(line, _Kept->Home);
        text += '\n';
    }

    return text;
}
