#include "stdafx.h"
#include "platform/MCPresenter.h"
#include "platform/MCFrameLog.h"
#include "platform/MCShowProbe.h"

namespace
{
    constexpr double NsPerMs = 1e6;
}

std::optional<MCRendererKind> MCRendererKindFromName(std::string_view name)
{
    auto equals = [name](std::string_view other)
    {
        return name.size() == other.size() && std::equal(name.begin(), name.end(), other.begin(), [](char a, char b)
                                                         { return std::tolower(static_cast<unsigned char>(a)) == b; });
    };

    if (equals("vulkan"))
    {
        return MCRendererKind::Vulkan;
    }

    if (equals("software"))
    {
        return MCRendererKind::Software;
    }

    return std::nullopt;
}

std::string_view MCRendererKindName(MCRendererKind kind)
{
    return kind == MCRendererKind::Software ? "software" : "vulkan";
}

std::expected<void, std::string> MCPresenter::DiscardMinimised(const MCFrame& frame)
{
    _Pacing.Reaches(SDL_WINDOW_MINIMIZED, SDL_GetTicksNS());
    return Discard(frame);
}

bool MCScreenPacing::Reaches(SDL_Window& window)
{
    _RefreshHz = RefreshOf(window);
    return Reaches(SDL_GetWindowFlags(&window), SDL_GetTicksNS());
}

bool MCScreenPacing::Reaches(SDL_WindowFlags flags, uint64_t nowNs)
{
    const bool inFront = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;

    if (_InFront && !inFront)
    {
        _LeftFrontNs = nowNs;
    }

    _InFront = inFront;
    // A hidden window (the tests') is drawn as ever, its frames read back, and never held.
    _Hidden = (flags & SDL_WINDOW_HIDDEN) != 0;
    bool reached = true;

    if (_Hidden)
    {
        reached = true;
    }
    else if ((flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) != 0)
    {
        reached = false;
    }
#if defined(__APPLE__)
    else if ((flags & SDL_WINDOW_FULLSCREEN) != 0 && !inFront && nowNs - _LeftFrontNs < SpaceSlideNs)
    {
        reached = false;
    }
#endif

    if (reached != _Reached)
    {
        MCFrameLog::Note(reached ? "screen: the frames reach it again"
                                 : std::format("screen: the frames can't reach it (the window {}); each held to a "
                                               "refresh",
                                               (flags & SDL_WINDOW_MINIMIZED) != 0  ? "minimized"
                                               : (flags & SDL_WINDOW_OCCLUDED) != 0 ? "covered"
                                                                                    : "sliding away"));
        _Unheld = false;
        _SoonShown = 0;
        _LastShownNs = 0;
    }

    _Reached = reached;
    return reached;
}

void MCScreenPacing::Shown(SDL_Window& window, double imageWaitMs, bool vsync)
{
    const uint64_t nowNs = SDL_GetTicksNS();
    Shown(imageWaitMs, vsync, RefreshOf(window), nowNs);

    if (_Limited && _Composed && _Steps.ReadDue(static_cast<int64_t>(nowNs)))
    {
        const MCFrameLog::Scope read("screen.clock");
        // The clock is the main screen's.
        const bool onMain = SDL_GetDisplayForWindow(&window) == SDL_GetPrimaryDisplay();
        Timed(onMain ? WindowsRefreshTimes() : std::nullopt, nowNs);
    }
}

void MCScreenPacing::Limit(bool limited)
{
    if (limited != std::exchange(_Limited, limited))
    {
        _Steps = {};
    }
}

void MCScreenPacing::Timed(const std::optional<MCRefreshTimes>& times, uint64_t nowNs)
{
    // The frame log's note of the display says a change ("in step with the screen", DisplayDescription).
    _Steps.Read(times, _RefreshHz, static_cast<int64_t>(nowNs));
}

void MCScreenPacing::Shown(double imageWaitMs, bool vsync, double refreshHz, uint64_t nowNs)
{
    _RefreshHz = refreshHz;
    const double refreshMs = 1000.0 / (refreshHz > 0.0 ? refreshHz : FallbackHz);
    const bool soon = _LastShownNs != 0 && static_cast<double>(nowNs - _LastShownNs) / NsPerMs < refreshMs / 2.0;
    _LastShownNs = nowNs;
    const bool wasUnheld = _Unheld;

    if (!vsync || imageWaitMs >= UnheldImageWaitMs)
    {
        // Without vsync the frames aren't meant to be held; a wait for an image is the screen holding them.
        _Unheld = false;
        _SoonShown = 0;
    }
    else if (!_Unheld)
    {
        // With vsync the screen takes a frame a refresh: a few of the frames queued for it come at once, never this
        // many in a row.
        _SoonShown = soon ? _SoonShown + 1 : 0;
        _Unheld = _SoonShown >= UnheldFrames;
    }

    if (_Unheld != wasUnheld)
    {
        MCFrameLog::Note(_Unheld ? std::format("screen: not holding the frames shown (vsync on, an image at once {} "
                                               "times in a row); each held to {:.0f}% of a refresh at {:.0f} Hz",
                                               UnheldFrames, UnheldShare * 100.0, 1000.0 / refreshMs)
                                 : "screen: holding the frames shown again");
    }
}

double MCScreenPacing::HoldMs() const
{
    const double refreshMs = 1000.0 / (_RefreshHz > 0.0 ? _RefreshHz : FallbackHz);

    if (_Hidden)
    {
        return 0.0;
    }

    if (!_Reached)
    {
        return refreshMs;
    }

    // Not both: the screen's hold is looked for with vsync on, the limit is for vsync off.
    return _Limited ? refreshMs : _Unheld ? refreshMs * UnheldShare : 0.0;
}

void MCScreenPacing::Took(double spentMs)
{
    if (_Limited)
    {
        _Steps.Took(std::llround(spentMs * NsPerMs));
    }
}

double MCScreenPacing::HoldLeftMs(double spentMs, uint64_t nowNs) const
{
    const double holdMs = HoldMs();

    if (holdMs <= 0.0 || !_Limited || !_Reached)
    {
        return holdMs > 0.0 ? holdMs - spentMs : 0.0;
    }

    if (MCShowProbe::Asked().OldHold)
    {
        return holdMs * UnheldShare - spentMs;
    }

    const int64_t startedNs = static_cast<int64_t>(nowNs) - std::llround(spentMs * NsPerMs);
    const int64_t nextNs = _Steps.NextStartNs(startedNs, std::llround(holdMs * NsPerMs));
    return static_cast<double>(nextNs - static_cast<int64_t>(nowNs)) / NsPerMs;
}

uint32_t MCFrameQueuePacing::Worked(double workMs, double refreshHz, double takenGapMs)
{
    ++_Frame;
    const double refreshMs = 1000.0 / (refreshHz > 0.0 ? refreshHz : MCScreenPacing::FallbackHz);
    // The last frame, its work in time, taken a refresh late: not a load's frame nor a stall; only on a known refresh.
    const bool shownLate = _Frames == Fewest && refreshHz > 0.0 && _LastWorkMs <= refreshMs * NearShare &&
                           takenGapMs > refreshMs * LateShare && takenGapMs <= refreshMs * LateMostShare;
    _LastWorkMs = workMs;

    if (workMs > refreshMs * ClearShare || shownLate)
    {
        _LastUnclear = _Frame;
    }

    if ((workMs > refreshMs * NearShare && workMs <= refreshMs * StallShare) || shownLate)
    {
        _NearAt[_NextNear] = _Frame;
        _NextNear = (_NextNear + 1) % NearToQueue;
    }

    if (workMs >= LoadMs)
    {
        _FewestFrom.reset();
        _ClearWait = ClearFor;
    }

    // The oldest of the last near frames.
    const uint64_t oldestNear = _NearAt[_NextNear];

    if (_Frames == Fewest && oldestNear != 0 && _Frame - oldestNear < NearWithin)
    {
        _Frames = Most;
        _ClearWait = _FewestFrom.has_value() && _Frame - *_FewestFrom < LastedFor ? ClearForAfterShort : ClearFor;
    }
    else if (_Frames == Most && _Frame - _LastUnclear >= _ClearWait)
    {
        _Frames = Fewest;
        _FewestFrom = _Frame;
    }

    return _Frames;
}

double MCScreenPacing::RefreshOf(SDL_Window& window)
{
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(&window));
    return mode != nullptr ? static_cast<double>(mode->refresh_rate) : 0.0;
}

std::expected<std::vector<uint8_t>, std::string> MCPresenter::ReadScreen(const MCFrame& frame)
{
    const auto size = static_cast<ptrdiff_t>(frame.Width) * frame.Height;
    std::vector<uint8_t> pixels(frame.Pixels.begin(), frame.Pixels.begin() + size);
    MCRenderer::ComposeUnderlays(frame.Screen.get(), pixels, MCRect{0, 0, frame.Width - 1, frame.Height - 1});
    return pixels;
}

SDL_Color MCFadedColor(SDL_Color color, int fade, bool scales)
{
    constexpr int Black = 255;
    const int level = std::clamp(fade, 0, Black);
    const auto faded = [level, scales](uint8_t component)
    {
        const int value = static_cast<int>(component);
        // Rounded to the nearest, as the GPU's composite writes it.
        return static_cast<uint8_t>(scales ? (value * (Black - level) + Black / 2) / Black
                                           : std::max(value - level, 0));
    };

    return SDL_Color{faded(color.r), faded(color.g), faded(color.b), color.a};
}

SDL_Color MCFadedSurround(const MCFrame& frame)
{
    SDL_Color faded = MCFadedColor(frame.Surround, frame.Fade, frame.FadeScales);
    faded.a = SDL_ALPHA_OPAQUE;
    return faded;
}

MCViewport MCPresentViewport(int outputWidth, int outputHeight, int viewWidth, int viewHeight,
                             const MCPresentation& presentation)
{
    MCViewport view;

    if (outputWidth <= 0 || outputHeight <= 0 || viewWidth <= 0 || viewHeight <= 0)
    {
        return view;
    }

    const float outW = static_cast<float>(outputWidth);
    const float outH = static_cast<float>(outputHeight);

    if (presentation.Stretch)
    {
        return MCViewport{0.0f, 0.0f, outW, outH};
    }

    const float logW = static_cast<float>(viewWidth);
    const float logH = static_cast<float>(viewHeight);
    const float wantAspect = logW / logH;
    const float realAspect = outW / outH;

    if (presentation.IntegerScale)
    {
        float scale = wantAspect > realAspect ? static_cast<float>(outputWidth / viewWidth)
                                              : static_cast<float>(outputHeight / viewHeight);

        if (scale < 1.0f)
        {
            scale = 1.0f;
        }

        view.W = std::floor(logW * scale);
        view.H = std::floor(logH * scale);
        view.X = (outW - view.W) / 2.0f;
        view.Y = (outH - view.H) / 2.0f;
    }
    else if (const int whole = std::min(outputWidth / viewWidth, outputHeight / viewHeight);
             whole > 1 && outputWidth - whole * viewWidth < whole && outputHeight - whole * viewHeight < whole)
    {
        // Port fix: a view that fits a whole number of times, with less than one of its pixels' worth to spare either way
        // (a screen AUTO gives the window: MCDisplay::FollowingScreenSize), shown that many times its size, centred,
        // so each of its pixels takes as many of the window's; letterboxed, the pixel or two it falls short were spread
        // over it, one of its columns or rows a window pixel wider.
        view.W = logW * static_cast<float>(whole);
        view.H = logH * static_cast<float>(whole);
        view.X = (outW - view.W) / 2.0f;
        view.Y = (outH - view.H) / 2.0f;
    }
    else if (std::fabs(wantAspect - realAspect) < 0.0001f)
    {
        view = {0.0f, 0.0f, outW, outH};
    }
    else if (wantAspect > realAspect)
    {
        const float scale = outW / logW;
        view.X = 0.0f;
        view.W = outW;
        view.H = std::floor(logH * scale);
        view.Y = (outH - view.H) / 2.0f;
    }
    else
    {
        const float scale = outH / logH;
        view.Y = 0.0f;
        view.H = outH;
        view.W = std::floor(logW * scale);
        view.X = (outW - view.W) / 2.0f;
    }

    // Port fix: from a whole window pixel, where SDL's logical presentation draws it (it floors the offset), so the GPU's
    // blit, the mouse and a screenshot take the same one. An odd pixel to spare (AUTO's 853 lines across 2560, three
    // each) left the offset at .5: the GPU drew from 1, the mouse took it as .5, SDL from 0.
    view.X = std::floor(view.X);
    view.Y = std::floor(view.Y);
    return view;
}

std::optional<std::string> MCMenusFailure::Noted(std::string_view presenter,
                                                 const std::expected<void, std::string>& drawn, MCClock::time_point now)
{
    if (drawn)
    {
        if (!_Lasting.empty())
        {
            SDL_Log("%.*s: the menus are drawn again", static_cast<int>(presenter.size()), presenter.data());
            _Lasting.clear();
        }

        _FailedFrames = 0;
        return std::nullopt;
    }

    _Failing =
        _FailedFrames == 0 ? MCClock::duration{} : _Failing + std::min<MCClock::duration>(now - _LastFailed, MostGap);
    _LastFailed = now;

    // Counted no further than lasting asks.
    _FailedFrames = std::min(_FailedFrames + 1, LastingFrames);

    if (drawn.error() == _Lasting)
    {
        return std::nullopt;
    }

    _Lasting = drawn.error();
    std::string error = std::format("the menus aren't drawn: {}", _Lasting);
    SDL_Log("%.*s: %s", static_cast<int>(presenter.size()), presenter.data(), error.c_str());
    return error;
}

std::optional<std::string> MCMenusFailure::Lasted(MCClock::time_point now) const
{
    if (_FailedFrames < LastingFrames ||
        _Failing + std::min<MCClock::duration>(now - _LastFailed, MostGap) < LastingTime)
    {
        return std::nullopt;
    }

    return _Lasting;
}
