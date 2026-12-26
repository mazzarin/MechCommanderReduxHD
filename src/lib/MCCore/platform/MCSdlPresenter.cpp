#include "stdafx.h"
#include "platform/MCSdlPresenter.h"
#include "platform/MCFrameLog.h"

namespace
{
    /// <summary>
    /// A probe's, never merged: MC_PROBE_OLD_SHOW=1 shows frames by the renderer's vsync, as 0.9.5 does, and
    /// MC_PROBE_WORK_MS spins that long each frame before its show. MC_PROBE_NO_TIMES=1 leaves Windows' refresh times out,
    /// so the frames go by the screen's rate alone while their work is near a refresh, else by the renderer's vsync.
    /// </summary>
    struct MCProbe
    {
        bool OldShow = false;
        double WorkMs = 0.0;
        bool NoTimes = false;
    };

    const MCProbe& Probe()
    {
        static const MCProbe probe = []
        {
            const char* const oldShow = SDL_getenv("MC_PROBE_OLD_SHOW");
            const char* const workMs = SDL_getenv("MC_PROBE_WORK_MS");
            const char* const noTimes = SDL_getenv("MC_PROBE_NO_TIMES");
            return MCProbe{.OldShow = oldShow != nullptr && std::string_view(oldShow) == "1",
                           .WorkMs = workMs != nullptr ? SDL_atof(workMs) : 0.0,
                           .NoTimes = noTimes != nullptr && std::string_view(noTimes) == "1"};
        }();
        return probe;
    }

    /// <summary>The probe's settings, once in each frame log.</summary>
    void NoteProbe()
    {
        static bool noted = false;

        if (!MCFrameLog::Enabled())
        {
            noted = false;
        }
        else if (!std::exchange(noted, true))
        {
            MCFrameLog::Note(std::format("probe: frames shown {}, {:.1f} ms of work added to each",
                                         Probe().OldShow   ? "the old way (MC_PROBE_OLD_SHOW=1)"
                                         : Probe().NoTimes ? "the new way without Windows' times (MC_PROBE_NO_TIMES=1)"
                                                           : "the new way",
                                         Probe().WorkMs));
        }
    }

    /// <summary>The probe's work: the processor kept busy, as a frame's own work would.</summary>
    void ProbeWork()
    {
        if (Probe().WorkMs <= 0.0)
        {
            return;
        }

        const MCFrameLog::Scope part("probe.work");
        constexpr double NsPerMs = 1e6;
        const uint64_t endNs = SDL_GetTicksNS() + static_cast<uint64_t>(Probe().WorkMs * NsPerMs);

        while (SDL_GetTicksNS() < endNs)
        {
            SDL_CPUPauseInstruction();
        }
    }

    std::string SdlError(std::string_view what)
    {
        return std::format("{}: {}", what, SDL_GetError());
    }

    /// <summary>
    /// Port-only: the menus drawn by <paramref name="renderer"/>'s graphics chip where it has one, as the GPU renderer's
    /// are; none on SDL's software one.
    /// </summary>
    std::unique_ptr<MCUiSdl> ChipFor(SDL_Renderer& renderer)
    {
        return MCUiSdl::DrawsOnChip(renderer) ? std::make_unique<MCUiSdl>(renderer) : nullptr;
    }

    /// <summary>
    /// Whether <paramref name="renderer"/> takes the screen's 8-bit texture itself: else SDL converts all of it to
    /// another format after an upload of any size.
    /// </summary>
    bool TakesIndexed(SDL_Renderer& renderer)
    {
        const auto* format = static_cast<const SDL_PixelFormat*>(SDL_GetPointerProperty(
            SDL_GetRendererProperties(&renderer), SDL_PROP_RENDERER_TEXTURE_FORMATS_POINTER, nullptr));

        while (format != nullptr && *format != SDL_PIXELFORMAT_UNKNOWN && *format != SDL_PIXELFORMAT_INDEX8)
        {
            ++format;
        }

        return format != nullptr && *format == SDL_PIXELFORMAT_INDEX8;
    }
}

std::expected<std::unique_ptr<MCSdlPresenter>, std::string> MCSdlPresenter::Create(std::shared_ptr<SDL_Window> window,
                                                                                   bool vsync,
                                                                                   const MCPresentation& presentation)
{
    auto presenter = std::make_unique<MCSdlPresenter>(Key{});
    presenter->_Window = std::move(window);
    presenter->_Presentation = presentation;
    // Port-only: on Direct3D 11, three buffers and a frame latency waitable (MCSdlDirect3D).
    SDL_SetHint(MCSdlDirect3D::WaitableHint, "1");
    presenter->_Renderer.reset(SDL_CreateRenderer(presenter->_Window.get(), nullptr));
    // Only this renderer's: no other is waited for (a renderer SDL makes for itself, or this one's device remade).
    SDL_ResetHint(MCSdlDirect3D::WaitableHint);

    if (presenter->_Renderer == nullptr)
    {
        return std::unexpected(SdlError("SDL_CreateRenderer"));
    }

    presenter->_VSync = vsync;
    const char* const name = SDL_GetRendererName(presenter->_Renderer.get());
    presenter->_MayPace = MCRefreshPacing::Suits(name != nullptr ? name : "", WindowsComposes()) && !Probe().OldShow;
    presenter->ApplyVSync(true);
    presenter->_TakesIndexed = TakesIndexed(*presenter->_Renderer);
    presenter->_Direct3D = std::make_unique<MCSdlDirect3D>(*presenter->_Renderer);
    presenter->_UiChip = ChipFor(*presenter->_Renderer);
    presenter->_WindowId = SDL_GetWindowID(presenter->_Window.get());
    presenter->_Watching = SDL_AddEventWatch(Watch, presenter.get());

    if (!presenter->_Watching)
    {
        SDL_Log("MCSdlPresenter: no watch on SDL's events (%s): the picture stops if the graphics device is reset",
                SDL_GetError());
    }

    presenter->_Direct3D->SetVSync(vsync);
    presenter->_Palette.reset(SDL_CreatePalette(256));

    if (presenter->_Palette == nullptr)
    {
        return std::unexpected(SdlError("SDL_CreatePalette"));
    }

    return presenter;
}

// The textures go first, then the palette, the renderer and (if the display let it go) the window: the members'
// order.
MCSdlPresenter::~MCSdlPresenter()
{
    if (_Watching)
    {
        SDL_RemoveEventWatch(Watch, this);
    }
}

bool SDLCALL MCSdlPresenter::Watch(void* self, SDL_Event* event)
{
    auto& presenter = *static_cast<MCSdlPresenter*>(self);

    // The event's window is read only from the renderer's own events.
    std::atomic<bool>* const noted = event->type == SDL_EVENT_RENDER_DEVICE_RESET    ? &presenter._DeviceReset
                                     : event->type == SDL_EVENT_RENDER_TARGETS_RESET ? &presenter._TargetsReset
                                     : event->type == SDL_EVENT_RENDER_DEVICE_LOST   ? &presenter._DeviceLost
                                                                                     : nullptr;

    if (noted != nullptr && event->render.windowID == presenter._WindowId)
    {
        noted->store(true, std::memory_order_relaxed);
    }

    return true;
}

void MCSdlPresenter::TakeResets()
{
    const bool device = _DeviceReset.exchange(false, std::memory_order_relaxed);
    const bool targets = _TargetsReset.exchange(false, std::memory_order_relaxed);

    if (device)
    {
        SDL_Log("MCSdlPresenter: the graphics device was reset: its pictures are made again");
        // The palette's own texture goes with the last texture that takes it (SDL's), so it's made again too.
        _Target.reset();
        _Texture.reset();
        _Overlay.reset();
        _OverlayDrawn.reset();
        _UiChip.reset();
    }

    if ((device || targets) && _UiChip == nullptr)
    {
        _UiChip = ChipFor(*_Renderer);
    }
}

std::string MCSdlPresenter::Name() const
{
    return std::format("software ({})", SDL_GetRendererName(_Renderer.get()));
}

void MCSdlPresenter::SetPresentation(const MCPresentation& presentation)
{
    const bool linearChanged = presentation.Linear != _Presentation.Linear;
    _Presentation = presentation;

    if (linearChanged)
    {
        // The RGBA step is made (or dropped) with the textures.
        _Width = 0;
        _Height = 0;
    }

    if (_View.w > 0 && _View.h > 0)
    {
        ApplyPresentation(_View, _ViewComposited);
    }
}

void MCSdlPresenter::SetVSync(bool on)
{
    _VSync = on;
    ApplyVSync(true);
    _Direct3D->SetVSync(on);
}

MCRefreshPacing::MCScreen MCSdlPresenter::ScreenNow() const
{
    if ((SDL_GetWindowFlags(_Window.get()) & SDL_WINDOW_FULLSCREEN) != 0 &&
        SDL_GetWindowFullscreenMode(_Window.get()) != nullptr)
    {
        return {};
    }

    const SDL_DisplayID id = SDL_GetDisplayForWindow(_Window.get());
    const SDL_DisplayMode* const mode = SDL_GetCurrentDisplayMode(id);
    return {.Hz = mode != nullptr ? static_cast<double>(mode->refresh_rate) : 0.0,
            .Timed = id == SDL_GetPrimaryDisplay() && !Probe().NoTimes};
}

bool MCSdlPresenter::KeepsRefreshes() const
{
    return MCRefreshPacing::Keeps(ScreenNow().Hz, _Refreshes.has_value() && !_Refreshes->ByRate(),
                                  _QueuedFrames > MCFrameQueuePacing::Fewest);
}

void MCSdlPresenter::ApplyVSync(bool mayKeep)
{
    _Refreshes.reset();

    if (_MayPace && _VSync)
    {
        _Refreshes = mayKeep ? MCRefreshPacing::Begin(WindowsRefreshes(), ScreenNow()) : std::nullopt;

        if (_Refreshes.has_value() && !KeepsRefreshes())
        {
            _Refreshes.reset();
        }

        if (_Refreshes.has_value())
        {
            _Refreshes->Ahead(_QueuedFrames > MCFrameQueuePacing::Fewest);
        }

        SDL_Log("MCSdlPresenter: the frames are kept to the screen's refreshes by %s",
                !_Refreshes.has_value() ? "the renderer's vsync"
                : _Refreshes->ByRate()  ? "the game, at the screen's rate alone"
                                        : "the game, at Windows' refresh times");
    }

    const int wanted = _VSync && !_Refreshes.has_value() ? 1 : 0;
    int set = 0;

    // Direct3D 9 resets its device to change it, so not for nothing.
    if (!_MayPace || !SDL_GetRenderVSync(_Renderer.get(), &set) || set != wanted)
    {
        SDL_SetRenderVSync(_Renderer.get(), wanted);
    }
}

MCVSyncBy MCSdlPresenter::VSyncBy() const
{
    return !_Refreshes.has_value() ? MCVSyncBy::Renderer : _Refreshes->ByRate() ? MCVSyncBy::Rate : MCVSyncBy::Times;
}

std::expected<void, std::string> MCSdlPresenter::Discard(const MCFrame&)
{
    _ShownEndNs = 0;
    _ScreenWaitMs = 0.0;
    return {};
}

void MCSdlPresenter::ShowBeforeInput()
{
    if (_Refreshes.has_value() ? !_Refreshes->StartWaits() : !_Direct3D->ScreenDue())
    {
        return;
    }

    const uint64_t startNs = SDL_GetTicksNS();
    WaitForScreen(false);

    // The screen's hold, as a wait for an image is (MCScreenPacing), and not the frame's work (MCFrameQueuePacing).
    const uint64_t waitNs = SDL_GetTicksNS() - startNs;
    constexpr double NsPerMs = 1e6;
    _ScreenWaitMs += static_cast<double>(waitNs) / NsPerMs;

    if (_ShownEndNs != 0)
    {
        _ShownEndNs += waitNs;
    }
}

std::expected<void, std::string> MCSdlPresenter::EnsureTextures(int width, int height)
{
    if (width == _Width && height == _Height && _Texture != nullptr)
    {
        return {};
    }

    _Target.reset();
    _Texture.reset();
    _Composer.Forget();

    _Width = 0;
    _Height = 0;
    _Texture.reset(
        SDL_CreateTexture(_Renderer.get(), SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STREAMING, width, height));

    if (_Texture == nullptr)
    {
        return std::unexpected(SdlError("SDL_CreateTexture(INDEX8)"));
    }

    if (!SDL_SetTexturePalette(_Texture.get(), _Palette.get()))
    {
        return std::unexpected(SdlError("SDL_SetTexturePalette"));
    }

    SDL_SetTextureBlendMode(_Texture.get(), SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(_Texture.get(), SDL_SCALEMODE_NEAREST);

    if (_Presentation.Linear)
    {
        // A palette lookup can't be filtered, so the screen is expanded to RGBA at its own size first.
        _Target.reset(
            SDL_CreateTexture(_Renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));

        if (_Target != nullptr)
        {
            SDL_SetTextureBlendMode(_Target.get(), SDL_BLENDMODE_NONE);
            SDL_SetTextureScaleMode(_Target.get(), SDL_SCALEMODE_LINEAR);
        }
    }

    _Width = width;
    _Height = height;
    return {};
}

void MCSdlPresenter::ApplyPresentation(const SDL_Rect& view, bool composited)
{
    _View = view;
    _ViewComposited = composited;
    SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_LETTERBOX;

    if (_Presentation.Stretch)
    {
        mode = SDL_LOGICAL_PRESENTATION_STRETCH;
    }
    else if (_Presentation.IntegerScale || composited)
    {
        // Port fix: a frame composited at the window's pixels is shown one to one, centred: letterboxed, SDL stretched
        // it over the pixel or two a whole-multiple view leaves (MCPresentViewport), one column or row twice.
        mode = SDL_LOGICAL_PRESENTATION_INTEGER_SCALE;
    }

    SDL_SetRenderLogicalPresentation(_Renderer.get(), view.w, view.h, mode);
}

SDL_Rect MCSdlPresenter::ShownRect(const MCFrame& frame)
{
    return frame.ScaledOutput() ? SDL_Rect{0, 0, frame.OutputWidth, frame.OutputHeight} : frame.View;
}

std::expected<void, std::string> MCSdlPresenter::Upload(const MCFrame& frame)
{
    TakeResets();

    if (DeviceLost())
    {
        return std::unexpected(std::string("the graphics device is lost, and SDL couldn't make another"));
    }

    const int width = frame.ScaledOutput() ? frame.OutputWidth : frame.Width;
    const int height = frame.ScaledOutput() ? frame.OutputHeight : frame.Height;

    if (auto made = EnsureTextures(width, height); !made)
    {
        return made;
    }

    if (frame.ColorsChanged || frame.Fade != _Fade || frame.FadeScales != _FadeScales)
    {
        // The screen fade, on the colours: every pixel is a palette index here.
        std::array<SDL_Color, 256> colors;

        for (size_t i = 0; i < colors.size(); ++i)
        {
            const SDL_Color& color = frame.Colors[i];
            colors[i] = MCFadedColor(color, frame.Fade, frame.FadeScales);
        }

        SDL_SetPaletteColors(_Palette.get(), colors.data(), 0, 256);
        _Fade = frame.Fade;
        _FadeScales = frame.FadeScales;
    }

    // The view at the window's pixels when it's scaled (the UI taken nearest, the underlays at their own resolution),
    // else the screen at its size; uploaded where it changed.
    const MCFrameComposer::MCPicture picture = _Composer.Compose(frame, _ComposeWorkers);
    SDL_assert(picture.Changed.empty() || (picture.Width == width && picture.Height == height));

    // Port-only: with nothing changed, a pixel is sent all the same: SDL refuses it when the graphics device is gone,
    // and the texture's pixels with it (its present says nothing of that, and drawing such a texture can crash). Not
    // where SDL converts the texture: it refuses nothing there, and converts all of it again.
    static constexpr std::array<SDL_Rect, 1> OnePixel = {SDL_Rect{0, 0, 1, 1}};
    const bool asks = picture.Changed.empty() && !picture.Pixels.empty() && _TakesIndexed;
    const std::span<const SDL_Rect> boxes = asks ? std::span<const SDL_Rect>(OnePixel) : picture.Changed;

    for (const SDL_Rect& box : boxes)
    {
        const size_t at = static_cast<size_t>(box.y) * static_cast<size_t>(picture.Width) + static_cast<size_t>(box.x);

        if (!SDL_UpdateTexture(_Texture.get(), &box, picture.Pixels.subspan(at).data(), picture.Width))
        {
            _Composer.Forget();
            return std::unexpected(SdlError(std::format("SDL_UpdateTexture({},{} {}x{})", box.x, box.y, box.w, box.h)));
        }
    }

    if (const SDL_Rect shown = ShownRect(frame); shown.x != _View.x || shown.y != _View.y || shown.w != _View.w ||
                                                 shown.h != _View.h || frame.ScaledOutput() != _ViewComposited)
    {
        ApplyPresentation(shown, frame.ScaledOutput());
    }

    return {};
}

std::expected<void, std::string> MCSdlPresenter::Present(const MCFrame& frame)
{
    // The frame log's parts: the frame, the menus over it and the show (with the log open, the renderer's queue is run
    // at each part's end, so each part's draws count in it, not in the show).
    std::optional<MCFrameLog::Scope> part(std::in_place, "present.frame");

    // Redux HD: on Direct3D 9, the refreshes kept by the game or by the renderer's vsync, whichever is better now.
    if (_MayPace && _VSync && _Refreshes.has_value() != KeepsRefreshes())
    {
        ApplyVSync(!_Refreshes.has_value());
    }

    auto uploaded = Upload(frame);

    // Port fix: a device gone since the last frame (its driver restarted) fails the upload first, and SDL makes another
    // only as it shows a frame: shown then, and the frame uploaded again, or none would ever be.
    if (!uploaded && _Direct3D->DeviceGone())
    {
        SDL_Log("MCSdlPresenter: %s; the graphics device is gone, SDL makes another", uploaded.error().c_str());
        part.reset();
        {
            const MCFrameLog::ShowScope show("present.show");
            SDL_RenderPresent(_Renderer.get());
        }

        part.emplace("present.frame");
        uploaded = Upload(frame);
    }

    if (!uploaded)
    {
        return uploaded;
    }

    // Port-only: a frame that can't reach the screen isn't drawn (MCScreenPacing): the window covered, or its Space
    // sliding away, where the renderer's wait for an image lasts a second.
    if (!_Pacing.Reaches(*_Window))
    {
        _ShownEndNs = 0;
        _ScreenWaitMs = 0.0;
        return {};
    }

    // Its drawing and show, timed: the renderer waits for the screen's image as it starts drawing into it.
    const uint64_t drawStart = SDL_GetPerformanceCounter();

    // Port-only: the window around the view in the frame's surround (the menus' stone colour), faded with the picture.
    const SDL_Color surround = MCFadedSurround(frame);
    SDL_SetRenderDrawColor(_Renderer.get(), surround.r, surround.g, surround.b, surround.a);
    SDL_RenderClear(_Renderer.get());
    const SDL_Rect shown = ShownRect(frame);
    const SDL_FRect view{static_cast<float>(shown.x), static_cast<float>(shown.y), static_cast<float>(shown.w),
                         static_cast<float>(shown.h)};

    if (_Target != nullptr)
    {
        // Converted at the screen's size, then filtered up.
        SDL_SetRenderLogicalPresentation(_Renderer.get(), 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_SetRenderTarget(_Renderer.get(), _Target.get());
        SDL_RenderTexture(_Renderer.get(), _Texture.get(), nullptr, nullptr);
        SDL_SetRenderTarget(_Renderer.get(), nullptr);
        ApplyPresentation(shown, frame.ScaledOutput());
        SDL_RenderClear(_Renderer.get());
        SDL_RenderTexture(_Renderer.get(), _Target.get(), &view, nullptr);
    }
    else
    {
        SDL_RenderTexture(_Renderer.get(), _Texture.get(), &view, nullptr);
    }

    RunQueueForLog();
    // Port-only (the WIP 14 review): menus that can't be drawn are the presenter's failure, said once while it lasts;
    // the frame is still shown (it stopped at them before: the window froze). A frame without them ends it, as the
    // Vulkan presenter's does.
    std::optional<std::string> menusFailed;

    if (frame.Overlay != nullptr && !frame.Overlay->Draws.empty())
    {
        part.emplace("present.menus");
        menusFailed = _MenusFailure.Noted("MCSdlPresenter", DrawOverlay(frame.Overlay, MCUiShown(frame.Fade)));
        RunQueueForLog();
    }
    else
    {
        menusFailed = _MenusFailure.Noted("MCSdlPresenter", {});
        ForgetOverlay();
    }

    part.reset();
    NoteProbe();
    ProbeWork();
    PaceQueue();

    // Port-only: a frame shown with no input read since the last (a load's pictures) waits for the screen here, as it
    // would have before the input (ShowBeforeInput); counted in the screen's hold below.
    // Redux HD: on Direct3D 9 (MCRefreshPacing), the frame waits for the screen to take the last one, whichever way it
    // started.
    if (_Refreshes.has_value() ? _Refreshes->ShowWaits() : _Direct3D->ScreenDue())
    {
        WaitForScreen(true);
    }

    const uint64_t showNs = SDL_GetTicksNS();

    if (MCFrameLog::ShowScope show("present.show"); !SDL_RenderPresent(_Renderer.get()))
    {
        return std::unexpected(SdlError("SDL_RenderPresent"));
    }

    _ShownEndNs = _Refreshes.has_value() ? showNs : SDL_GetTicksNS();
    _Direct3D->Presented();
    const uint64_t takenInNs = _Refreshes.has_value() ? _Refreshes->Shown(ScreenNow()) : 0;

    if (_Refreshes.has_value())
    {
        _TakenGapMs = _Refreshes->TakenGapMs();

        if (_Refreshes->LeftOut())
        {
            MCFrameLog::Count("refresh times left out");
        }
    }

    if (const uint32_t wakes = _Direct3D->TakeWakes(); wakes > 1 && MCFrameLog::Enabled())
    {
        MCFrameLog::Note(std::format("screen: the graphics chip kept awake {} times before this frame", wakes));
    }

    // The screen's hold: the wait for an image as the frame is drawn and shown, and the waits for the screen before it.
    _Pacing.Shown(*_Window,
                  static_cast<double>(SDL_GetPerformanceCounter() - drawStart) * 1000.0 /
                          static_cast<double>(SDL_GetPerformanceFrequency()) +
                      _ScreenWaitMs,
                  _VSync);
    _ScreenWaitMs = 0.0;

    // The frame handed to the screen: the frame log's time between these is the screen's (a benchmark's hitches).
    MCFrameLog::Presented(takenInNs);

    if (menusFailed.has_value())
    {
        return std::unexpected(std::move(*menusFailed));
    }

    return {};
}

std::expected<std::vector<SDL_Color>, std::string> MCSdlPresenter::ReadFrame(const MCFrame& frame)
{
    if (auto uploaded = Upload(frame); !uploaded)
    {
        return std::unexpected(uploaded.error());
    }

    // The upload's size: the window pixels of a scaled frame, else the screen's.
    const int width = frame.ScaledOutput() ? frame.OutputWidth : frame.Width;
    const int height = frame.ScaledOutput() ? frame.OutputHeight : frame.Height;
    SDL_Texture* target =
        SDL_CreateTexture(_Renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height);

    if (target == nullptr)
    {
        return std::unexpected(SdlError("SDL_CreateTexture(read frame)"));
    }

    SDL_SetRenderLogicalPresentation(_Renderer.get(), 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderTarget(_Renderer.get(), target);
    SDL_RenderTexture(_Renderer.get(), _Texture.get(), nullptr, nullptr);
    SDL_Surface* read = SDL_RenderReadPixels(_Renderer.get(), nullptr);
    SDL_SetRenderTarget(_Renderer.get(), nullptr);
    SDL_DestroyTexture(target);
    ApplyPresentation(ShownRect(frame), frame.ScaledOutput());

    if (read == nullptr)
    {
        return std::unexpected(SdlError("SDL_RenderReadPixels"));
    }

    SDL_Surface* rgba = SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(read);

    if (rgba == nullptr)
    {
        return std::unexpected(SdlError("SDL_ConvertSurface"));
    }

    std::vector<SDL_Color> pixels(static_cast<size_t>(width) * height);

    for (int y = 0; y < height && y < rgba->h; ++y)
    {
        std::memcpy(pixels.data() + static_cast<size_t>(y) * width,
                    static_cast<const uint8_t*>(rgba->pixels) + static_cast<ptrdiff_t>(y) * rgba->pitch,
                    static_cast<size_t>(std::min(width, rgba->w)) * sizeof(SDL_Color));
    }

    SDL_DestroySurface(rgba);
    return pixels;
}

std::expected<void, std::string> MCSdlPresenter::DrawOverlay(const std::shared_ptr<const MCUiDraws>& overlay,
                                                             float shown)
{
    if (_UiChip != nullptr)
    {
        MCFrameLog::Scope part("present.menus.chip");
        const uint64_t converted = _UiChip->Converted();
        SDL_SetRenderLogicalPresentation(_Renderer.get(), 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        auto drawn = _UiChip->Draw(overlay, shown);

        // The renderer runs what it was given only later, and the present says nothing of a failure then (Direct3D 11's
        // vertices not made): run here, the frame's work up to the menus, its failure the menus'.
        if (drawn && !SDL_FlushRenderer(_Renderer.get()))
        {
            drawn = std::unexpected(MCUiSdl::MCFailure{.What = SdlError("SDL_FlushRenderer"), .PartlyDrawn = true});
        }

        ApplyPresentation(_View, _ViewComposited);

        if (drawn)
        {
            // A redraw, as the CPU's are counted: the draws changed, converted again.
            _OverlayUploads += _UiChip->Converted() != converted ? 1 : 0;
            return {};
        }

        // Drawn by the CPU until the device is reset, the whole picture, said once: from this frame when the chip drew none of them,
        // else from the next (never both in one frame: the CPU's picture over the chip's part would show it twice).
        const bool partly = drawn.error().PartlyDrawn;
        SDL_Log("MCSdlPresenter: %s; the menus are drawn by the CPU from %s", drawn.error().What.c_str(),
                partly ? "the next frame" : "now on");
        _UiChip.reset();
        _OverlayDrawn.reset();
        _OverlayWhole = true;

        if (partly)
        {
            return {};
        }
    }

    // The menus' picture is drawn by the CPU where it changed (a tall change's rows shared with the composite's
    // threads) and uploaded there; else the one kept is shown again.
    if (overlay != _OverlayDrawn || _Overlay == nullptr)
    {
        MCFrameLog::Scope part("present.menus.draw");

        if (auto drawn = _Ui.Draw(*overlay, _ComposeWorkers); !drawn)
        {
            return drawn;
        }

        _OverlayStale.insert(_OverlayStale.end(), _Ui.Changed().begin(), _Ui.Changed().end());

        if (auto uploaded = UploadOverlay(); !uploaded)
        {
            return uploaded;
        }

        _OverlayDrawn = overlay;
        ++_OverlayUploads;
    }

    // Over the whole window, one picture pixel a window pixel, its colours faded with the frame (premultiplied: the
    // colour scaled, the coverage kept).
    constexpr float Full = 255.0f;
    const auto kept = static_cast<uint8_t>(std::lround(std::clamp(shown, 0.0f, 1.0f) * Full));
    SDL_SetTextureColorMod(_Overlay.get(), kept, kept, kept);
    SDL_SetRenderLogicalPresentation(_Renderer.get(), 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    const SDL_FRect whole{0.0f, 0.0f, static_cast<float>(_Overlay->w), static_cast<float>(_Overlay->h)};
    SDL_RenderTexture(_Renderer.get(), _Overlay.get(), nullptr, &whole);
    ApplyPresentation(_View, _ViewComposited);
    return {};
}

void MCSdlPresenter::ForgetOverlay()
{
    if (_UiChip != nullptr)
    {
        _UiChip->ForgetDraws();
    }

    _Ui.Forget();
    _OverlayDrawn.reset();
}

std::expected<void, std::string> MCSdlPresenter::UploadOverlay()
{
    const SDL_Surface& picture = *_Ui.Picture();

    if (_Overlay == nullptr || _Overlay->w != picture.w || _Overlay->h != picture.h)
    {
        _Overlay.reset(SDL_CreateTexture(_Renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                         picture.w, picture.h));

        if (_Overlay == nullptr)
        {
            return std::unexpected(SdlError(std::format("SDL_CreateTexture(the menus, {}x{})", picture.w, picture.h)));
        }

        SDL_SetTextureBlendMode(_Overlay.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        SDL_SetTextureScaleMode(_Overlay.get(), SDL_SCALEMODE_NEAREST);
        _OverlayWhole = true;
    }

    if (_OverlayWhole)
    {
        _OverlayStale.assign(1, SDL_Rect{0, 0, picture.w, picture.h});
    }

    for (const SDL_Rect& box : _OverlayStale)
    {
        const auto* from = static_cast<const uint8_t*>(picture.pixels) + static_cast<ptrdiff_t>(box.y) * picture.pitch +
                           static_cast<ptrdiff_t>(box.x) * SDL_BYTESPERPIXEL(picture.format);

        if (!SDL_UpdateTexture(_Overlay.get(), &box, from, picture.pitch))
        {
            return std::unexpected(
                SdlError(std::format("SDL_UpdateTexture(the menus, {},{} {}x{})", box.x, box.y, box.w, box.h)));
        }
    }

    _OverlayStale.clear();
    _OverlayWhole = false;
    return {};
}

void MCSdlPresenter::WaitForScreen(bool toShow)
{
    MCFrameLog::ShowScope part("screen.wait");

    if (_Refreshes.has_value())
    {
        if (toShow)
        {
            _Refreshes->WaitToShow();
        }
        else
        {
            _Refreshes->WaitToStart();
        }

        return;
    }

    NoteTaken(_Direct3D->WaitForScreen());

    if (const std::optional<uint32_t> timeouts = _Direct3D->TakeTimeouts(); timeouts.has_value())
    {
        MCFrameLog::NoteScreenWaits(*timeouts);
    }
}

void MCSdlPresenter::NoteTaken(bool took)
{
    const uint64_t nowNs = SDL_GetTicksNS();
    constexpr double NsPerMs = 1e6;
    _TakenGapMs = took && _TakenNs != 0 ? static_cast<double>(nowNs - _TakenNs) / NsPerMs : 0.0;
    _TakenNs = took ? nowNs : 0;
}

void MCSdlPresenter::PaceQueue()
{
    const double takenGapMs = std::exchange(_TakenGapMs, 0.0);

    // The loop's own holds would count as the frames' work.
    if (!(_Direct3D->Has() || _MayPace) || !_VSync || _ShownEndNs == 0 || _Pacing.HoldMs() > 0.0)
    {
        return;
    }

    constexpr double NsPerMs = 1e6;
    const uint32_t frames = _QueuePacing.Worked(static_cast<double>(SDL_GetTicksNS() - _ShownEndNs) / NsPerMs,
                                                _Pacing.RefreshHz(), takenGapMs);

    if (frames == _QueuedFrames)
    {
        return;
    }

    // Asked once a change: a device that refuses keeps the queue it has.
    _QueuedFrames = frames;

    if (_MayPace)
    {
        const bool ahead = frames > MCFrameQueuePacing::Fewest;

        if (_Refreshes.has_value())
        {
            _Refreshes->Ahead(ahead);
        }

        MCFrameLog::Note(std::format("screen: {} (the frames' work {} a refresh)",
                                     ahead ? "each frame started as the last is shown"
                                           : "each frame started once the screen has taken the last",
                                     ahead ? "near" : "well within"));
        return;
    }

    if (!_Direct3D->SetFrameLatency(frames))
    {
        SDL_Log("MCSdlPresenter: Direct3D refused a queue of %u frames", static_cast<unsigned>(frames));
        return;
    }

    MCFrameLog::Note(std::format("screen: up to {} frames queued (the frames' work {} a refresh)", frames,
                                 frames > MCFrameQueuePacing::Fewest ? "near" : "well within"));
}

void MCSdlPresenter::RunQueueForLog()
{
    if (MCFrameLog::Enabled() && !SDL_FlushRenderer(_Renderer.get()))
    {
        SDL_Log("MCSdlPresenter: the frame log's flush of the renderer's queue failed: %s", SDL_GetError());
    }
}

std::expected<std::vector<SDL_Color>, std::string> MCSdlPresenter::ReadOverlay(const MCUiDraws& overlay)
{
    if (auto drawn = _Ui.Draw(overlay); !drawn)
    {
        return std::unexpected(drawn.error());
    }

    // What it drew is uploaded with the next frame's menus drawn by the CPU (the overlay drawn last is drawn again
    // then); the chip's draw their own.
    if (_UiChip == nullptr)
    {
        _OverlayStale.insert(_OverlayStale.end(), _Ui.Changed().begin(), _Ui.Changed().end());

        if (!_Ui.Changed().empty())
        {
            _OverlayDrawn.reset();
        }
    }

    const SDL_Surface& picture = *_Ui.Picture();
    std::vector<SDL_Color> pixels(static_cast<size_t>(picture.w) * static_cast<size_t>(picture.h));

    for (int y = 0; y < picture.h; ++y)
    {
        std::memcpy(pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(picture.w),
                    static_cast<const uint8_t*>(picture.pixels) + static_cast<ptrdiff_t>(y) * picture.pitch,
                    static_cast<size_t>(picture.w) * sizeof(SDL_Color));
    }

    return pixels;
}

MCViewport MCSdlPresenter::Viewport(int viewWidth, int viewHeight) const
{
    SDL_FRect rect{};

    if (viewWidth == _View.w && viewHeight == _View.h && SDL_GetRenderLogicalPresentationRect(_Renderer.get(), &rect) &&
        rect.w > 0.0f && rect.h > 0.0f)
    {
        // Port fix: from the whole pixel SDL draws it from (it floors the offset), as MCPresentViewport gives it; a .5
        // offset (an odd pixel to spare) set the mouse and a screenshot half a pixel off.
        return MCViewport{std::floor(rect.x), std::floor(rect.y), rect.w, rect.h};
    }

    int width = 0;
    int height = 0;
    SDL_GetRenderOutputSize(_Renderer.get(), &width, &height);
    return MCPresentViewport(width, height, viewWidth, viewHeight, _Presentation);
}
