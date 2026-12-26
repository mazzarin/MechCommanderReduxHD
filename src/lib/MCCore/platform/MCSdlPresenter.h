#pragma once

#include "lib/MCWorkers.h"
#include "platform/MCFrameComposer.h"
#include "platform/MCPresenter.h"
#include "platform/MCRefreshPacing.h"
#include "platform/MCSdlDirect3D.h"
#include "platform/MCSdlHandle.h"
#include "platform/MCUiSdl.h"
#include "platform/MCUiSoftware.h"

/// <summary>
/// The software renderer's presenter: the CPU composites the screen's underlays (<see cref="MCRenderer::ComposeUnderlays"/>)
/// and SDL's 2D renderer (whichever backend it picks) shows the result from an <c>SDL_PIXELFORMAT_INDEX8</c> texture,
/// scaled into the window with <c>SDL_SetRenderLogicalPresentation</c>.
/// </summary>
class MCSdlPresenter final : public MCPresenter
{
    /// <summary>Only <see cref="Create"/> makes one.</summary>
    struct Key
    {
        explicit Key() = default;
    };

public:
    /// <summary>A presenter with no renderer yet.</summary>
    explicit MCSdlPresenter(Key) {}

    /// <summary>Makes SDL's renderer for <paramref name="window"/>.</summary>
    static std::expected<std::unique_ptr<MCSdlPresenter>, std::string> Create(std::shared_ptr<SDL_Window> window,
                                                                              bool vsync,
                                                                              const MCPresentation& presentation);

    ~MCSdlPresenter() override;

    MCRendererKind Kind() const override { return MCRendererKind::Software; }
    bool DeviceLost() const override { return _DeviceLost.load(std::memory_order_relaxed); }
    std::string Name() const override;
    bool CompositesOnGpu() const override { return false; }
    void SetPresentation(const MCPresentation& presentation) override;
    void SetVSync(bool on) override;
    std::expected<void, std::string> Present(const MCFrame& frame) override;
    /// <summary>Port-only: a frame not shown (its window minimised): the frames' work measured again from the next shown.</summary>
    std::expected<void, std::string> Discard(const MCFrame& frame) override;
    /// <summary>
    /// Port-only: with vsync on, waits until the screen can take another frame (MCSdlDirect3D::WaitForScreen), so the
    /// input read next is no older when its frame is shown; on Direct3D 9, as <see cref="_Refreshes"/> has it.
    /// </summary>
    void ShowBeforeInput() override;
    bool KeepsRefreshes() const override { return _Refreshes.has_value(); }
    std::expected<std::vector<SDL_Color>, std::string> ReadFrame(const MCFrame& frame) override;
    std::expected<std::vector<SDL_Color>, std::string> ReadOverlay(const MCUiDraws& overlay) override;
    uint64_t OverlayRedraws() const override { return _OverlayUploads; }
    bool MenusOnChip() const override { return _UiChip != nullptr; }
    MCViewport Viewport(int viewWidth, int viewHeight) const override;

private:
    /// <summary>SDL's events as they're sent: this renderer's resets noted for <see cref="TakeResets"/>.</summary>
    static bool SDLCALL Watch(void* self, SDL_Event* event);
    /// <summary>
    /// Port fix: after a reset of the graphics device (its driver restarted: Direct3D 11 lets go of every texture's
    /// texels) every picture kept on it is let go of, made again as it's next drawn: the frame's went on being written to a
    /// dead texture, and the window froze. The menus go back to the chip after any reset, had it failed to draw them.
    /// </summary>
    void TakeResets();
    /// <summary>Remakes the textures for a screen of <paramref name="width"/> x <paramref name="height"/>.</summary>
    std::expected<void, std::string> EnsureTextures(int width, int height);
    /// <summary>
    /// Uploads the frame's palette and pixels (composited by the CPU, at the window's pixels when
    /// <see cref="MCFrame::ScaledOutput"/>); port-only: only the pixels that changed since the last upload.
    /// </summary>
    std::expected<void, std::string> Upload(const MCFrame& frame);
    /// <summary>The part of the uploaded texture that is shown: the view, or the whole composite at the output's size.</summary>
    static SDL_Rect ShownRect(const MCFrame& frame);
    /// <summary>
    /// Fits <paramref name="view"/> into the window (SDL's logical presentation); port fix: one to one when it is a
    /// frame <paramref name="composited"/> at the window's pixels (<see cref="MCFrame::ScaledOutput"/>).
    /// </summary>
    void ApplyPresentation(const SDL_Rect& view, bool composited);
    /// <summary>
    /// Port-only: draws the menus' <paramref name="overlay"/> over the whole window, its colours times
    /// <paramref name="shown"/> (the fade): by the graphics chip behind SDL's renderer (<see cref="_UiChip"/>), else by
    /// the CPU when it isn't the overlay drawn last, the boxes it changed uploaded.
    /// </summary>
    std::expected<void, std::string> DrawOverlay(const std::shared_ptr<const MCUiDraws>& overlay, float shown);
    /// <summary>Port-only: the menus' picture uploaded to <see cref="_Overlay"/> where it changed since the last.</summary>
    std::expected<void, std::string> UploadOverlay();
    /// <summary>
    /// Port-only: lets go of the overlay drawn last, and of its pictures nothing else holds: a frame without menus has no
    /// use for them, and a battle has none for long.
    /// </summary>
    void ForgetOverlay();
    /// <summary>With the frame log open, runs the renderer's queued draws now, so they count in the part made.</summary>
    void RunQueueForLog();
    /// <summary>
    /// Port-only (Redux HD): a screen, for <see cref="_Refreshes"/>: which one, and its rate where the refreshes Windows
    /// gives are its (0: they aren't, or it isn't known).
    /// </summary>
    struct MCScreen
    {
        SDL_DisplayID Id = 0;
        double Hz = 0.0;
        bool operator==(const MCScreen&) const = default;
    };

    /// <summary>The screen the window is on.</summary>
    MCScreen ScreenNow() const;
    /// <summary>
    /// Sets the renderer's vsync for <see cref="_VSync"/>; Redux HD: off where the game keeps the refreshes itself
    /// (<see cref="_Refreshes"/>, begun anew, if <paramref name="mayPace"/>).
    /// </summary>
    void ApplyVSync(bool mayPace);
    /// <summary>
    /// Port-only (Redux HD): before a frame is drawn, the renderer's vsync back once Windows' refreshes aren't to be relied
    /// on, and the game's pacing tried again once the window is on another screen, or the screen at another rate.
    /// </summary>
    void CheckRefreshes();
    /// <summary>
    /// Port-only: as a frame is about to be shown, how many frames the screen may queue (<see cref="MCFrameQueuePacing"/>),
    /// from its work since the last was shown; with vsync on, while the screen holds the frames.
    /// </summary>
    void PaceQueue();
    /// <summary>
    /// Port-only: waits until the screen can take another frame (MCSdlDirect3D::WaitForScreen), as the frame's
    /// "screen.wait", the waits that time out counted for the reports (Redux HD: MCFrameLog::NoteScreenWaits). Redux HD: with
    /// <see cref="_Refreshes"/>, until the frame may start, or be shown (<paramref name="toShow"/>).
    /// </summary>
    void WaitForScreen(bool toShow);
    /// <summary>Port-only: a wait for the screen ended, the screen having taken a frame (<paramref name="took"/>) or not.</summary>
    void NoteTaken(bool took);

    /// <summary>The window shown in (the display's); destroyed after the renderer.</summary>
    std::shared_ptr<SDL_Window> _Window;
    MCSdlHandle<SDL_Renderer> _Renderer;
    /// <summary>Port-only: what's asked of SDL's Direct3D 11 renderer (Windows); destroyed before the renderer.</summary>
    std::unique_ptr<MCSdlDirect3D> _Direct3D;
    /// <summary>
    /// Port-only (Redux HD): the frames kept to the screen's refreshes by the game, the renderer's own vsync off: on SDL's
    /// Direct3D 9 renderer with vsync on (<see cref="_MayPace"/>). None: the renderer's vsync, or none asked for.
    /// </summary>
    std::optional<MCRefreshPacing> _Refreshes;
    bool _MayPace = false;
    /// <summary>The screen the pacing was last begun on, or tried.</summary>
    MCScreen _PacedOn;
    /// <summary>Port-only: how many frames the screen may queue, and how many it was last told.</summary>
    MCFrameQueuePacing _QueuePacing;
    uint32_t _QueuedFrames = MCFrameQueuePacing::Fewest;
    /// <summary>
    /// Port-only: when the last frame shown was handed over, later by the waits for the screen since (SDL_GetTicksNS;
    /// 0: not since one was held back): the next frame's work is measured from then. Redux HD: with
    /// <see cref="_Refreshes"/>, from the show's start, as the show doesn't wait for the screen: its time is work (a
    /// recorder that hooks it copies the frame there).
    /// </summary>
    uint64_t _ShownEndNs = 0;
    /// <summary>Port-only: how long the waits for the screen since the last frame shown took (ms), the screen's hold.</summary>
    double _ScreenWaitMs = 0.0;
    /// <summary>
    /// Port-only: when a wait for the screen last saw it take a frame (SDL_GetTicksNS; 0: the last wait didn't), and the
    /// time from the one before (ms; 0: none since the queue's pacing last read it).
    /// </summary>
    uint64_t _TakenNs = 0;
    double _TakenGapMs = 0.0;
    /// <summary>
    /// Port-only: SDL's word of a reset (set on whichever thread sent the event): of the device, or of its render targets
    /// alone (Direct3D 9, its textures kept).
    /// </summary>
    std::atomic<bool> _DeviceReset{false};
    std::atomic<bool> _TargetsReset{false};
    /// <summary>
    /// Port-only: SDL's word that the device is gone and it couldn't make another: nothing is drawn from then on (a
    /// texture made on no device crashes in SDL's Direct3D 11).
    /// </summary>
    std::atomic<bool> _DeviceLost{false};
    SDL_WindowID _WindowId = 0;
    bool _Watching = false;
    MCSdlHandle<SDL_Palette> _Palette;
    /// <summary>The screen, INDEX8.</summary>
    MCSdlHandle<SDL_Texture> _Texture;
    /// <summary>Port-only: whether the renderer takes INDEX8 itself (else SDL converts the texture).</summary>
    bool _TakesIndexed = false;
    /// <summary>With linear filtering: the screen converted to RGBA at its size, which is then scaled.</summary>
    MCSdlHandle<SDL_Texture> _Target;
    int _Width = 0;
    int _Height = 0;
    /// <summary>The view the logical presentation was set for.</summary>
    SDL_Rect _View{};
    /// <summary>Port fix: whether <see cref="_View"/> is a frame composited at the window's pixels.</summary>
    bool _ViewComposited = false;
    MCPresentation _Presentation;
    /// <summary>Port-only: whether vsync is on (SetVSync), for MCScreenPacing.</summary>
    bool _VSync = true;
    /// <summary>The screen fade the palette was last set with (<see cref="MCFrame::Fade"/>).</summary>
    int _Fade = 0;
    /// <summary>Port-only: whether that fade scaled the colours (<see cref="MCFrame::FadeScales"/>).</summary>
    bool _FadeScales = false;
    /// <summary>Port-only: the CPU's composite of the screen, kept: only what changed is composited and uploaded.</summary>
    MCFrameComposer _Composer;
    /// <summary>The most threads beside the game's that composite a scaled frame's rows.</summary>
    static constexpr size_t MostComposeHelpers = 3;
    /// <summary>Port-only: the threads that share a scaled frame's composite with the game's (MCComposeScaled).</summary>
    MCWorkers _ComposeWorkers{MCWorkers::HelpersFor(MostComposeHelpers), MCWorkers::Priority::Drawing};
    /// <summary>
    /// Port-only: the menus' draws drawn by the graphics chip behind SDL's renderer, when it isn't SDL's software one
    /// (MCUiSdl::DrawsOnChip); none: by the CPU (<see cref="_Ui"/>), as after the chip failed to draw them, until a reset.
    /// </summary>
    std::unique_ptr<MCUiSdl> _UiChip;
    /// <summary>
    /// Port-only: the menus' draws, drawn by the CPU (for the window only without <see cref="_UiChip"/>; else for reads:
    /// tests and screenshots), and their picture's texture (premultiplied RGBA).
    /// </summary>
    MCUiSoftware _Ui;
    MCSdlHandle<SDL_Texture> _Overlay;
    /// <summary>Port-only: the menus' draws <see cref="_Overlay"/> holds (MCRmlMenus hands the same ones out again
    /// while nothing changes).</summary>
    std::shared_ptr<const MCUiDraws> _OverlayDrawn;
    /// <summary>
    /// Port-only: the boxes of the menus' picture drawn since <see cref="_Overlay"/> was last uploaded (the tests'
    /// reads draw it too); the whole picture when the texture is new.
    /// </summary>
    std::vector<SDL_Rect> _OverlayStale;
    bool _OverlayWhole = true;
    /// <summary>
    /// Port-only, for the tests: how many times the menus' picture was drawn anew (by the CPU: drawn and uploaded; by
    /// the chip: new draws converted).
    /// </summary>
    uint64_t _OverlayUploads = 0;
};
