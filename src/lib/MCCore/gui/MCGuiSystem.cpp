#include "stdafx.h"
#include "gui/MCGuiSystem.h"
#include "color/MCPalette.h"
#include "engine/MCFont.h"
#include "gameos/MCSoundRenderer.h"
#include "gui/MCGuiConsole.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiInput.h"
#include "gui/MCGuiStartup.h"
#include "gui/MCHardwareCursor.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "linkup/MCSessionManager.h"
#include "gui/MCGuiSmackerWindow.h"
#include "gui/MCUpdateDisplay.h"
#include "main/MCFrameRecording.h"
#include "ui/MCRmlFlow.h"
#include "iface/MCTacticalInterface.h"
#include "iface/MCTouchpadTaps.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
#include "main/MCBenchmark.h"
#include "main/MCMapTrial.h"
#include "main/MCPreviewMap.h"
#include "main/MCPrefs.h"
#include "main/MCGamePaths.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPlanningActions.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCSystemConfig.h"
#include "main/MCTelemetry.h"
#include "main/MCUpdater.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSharpPictures.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "platform/MCThreadPriority.h"
#include "save/MCQuickSave.h"
#include "platform/MCRenderer.h"
#include "platform/MCSmacker.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCWeather.h"
#include "sprite/MCWeatherPace.h"
#include "vfx/MCVfxFunctions.h"
#include "sprite/MCShapeFile.h"

namespace
{
    /// <summary>A font for <see cref="MCGuiSystem::Start"/>; an empty file gives a font without letters.</summary>
    std::shared_ptr<MCGuiFont> LoadFont(std::string_view fileName)
    {
        std::expected<std::unique_ptr<MCGuiFont>, std::string> font = MCGuiFont::Create(fileName);
        return font ? std::shared_ptr<MCGuiFont>(std::move(*font)) : std::make_shared<MCGuiFont>();
    }

    /// <summary>Port-only: the window's screen as the frame log last noted it.</summary>
    std::string FrameLogScreen;

    /// <summary>Port-only: the refresh rate (Hz) of the screen <paramref name="display"/>'s window is on; 0 when not known.</summary>
    double RefreshOf(const MCDisplay& display)
    {
        const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(&display.Window()));
        return mode != nullptr ? mode->refresh_rate : 0.0;
    }

    /// <summary>Port-only: <paramref name="display"/>'s window, its screen and how it's drawn (DisplayDescription).</summary>
    std::string Describe(const MCDisplay& display)
    {
        SDL_Window* window = &display.Window();
        int width = 0;
        int height = 0;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        const bool fullScreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
        // Port-only (PREFS "BattleResolution"): the lines the battles are drawn at, where they're fewer.
        const float world = display.WorldScale();
        const std::string battles =
            world < 1.0f ? std::format(", battles at {} lines", std::lround(static_cast<float>(height) * world))
                         : std::string();
        return std::format("{}x{} pixels at {:.2f} Hz{}, {}, vsync {}, {}", width, height, RefreshOf(display), battles,
                           fullScreen ? "full screen" : "in a window",
                           GVSync                               ? "on"
                           : GUnlimitedFrames                   ? "off"
                           : display.Presenter().FramesInStep() ? "off, in step with the screen"
                                                                : "off, limited",
                           display.RendererName());
    }

    /// <summary>
    /// Port-only: the refresh rate (Hz) of the screen <paramref name="display"/>'s window is on, for the frame log
    /// (MCFrameLog::NextFrame), and a note when the window, its screen or how it's drawn changed, so a log says what
    /// it ran on and a hitch at a change shows beside it.
    /// </summary>
    double FrameLogRefresh(const MCDisplay& display)
    {
        if (std::string screen = std::format("display: {}", Describe(display)); screen != FrameLogScreen)
        {
            MCFrameLog::Note(screen);
            FrameLogScreen = std::move(screen);
        }

        return RefreshOf(display);
    }

    /// <summary>Whether a mission is up in its battle, played or not.</summary>
    bool InBattle()
    {
        return Scenario() != nullptr && Mission() != nullptr && Mission()->State == MCMissionState::Scenario;
    }

    /// <summary>
    /// Port-only (Redux HD): whether the battle up stands still: paused, behind the loading screen, or a match waiting for
    /// its host's start (MCScenario::Run).
    /// </summary>
    bool BattleStandsStill()
    {
        return InBattle() && (GamePaused || LoadingScreenUp || (MultiPlayer() != nullptr && !MultiPlayer()->InMission));
    }

    /// <summary>
    /// Port-only: whether a mission is played now (not paused, nor behind the loading screen, where a match waits for its
    /// players), <paramref name="display"/>'s window in front.
    /// </summary>
    bool PlaysInFront(const MCDisplay& display)
    {
        const bool played = InBattle() && !GamePaused && !LoadingScreenUp && !MCScreenChange::Dark();
        return played && (SDL_GetWindowFlags(&display.Window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
    }

    /// <summary>
    /// Port-only: whether the drawing threads run a step up now (MCRaiseDrawingThreads): while a mission the CPU draws
    /// is played in front, its frames held by vsync or, without it, by the game (MCScreenPacing::Limit), so that one
    /// done early leaves the cores to the rest. Frames that all outlast the game's hold took about 5% of the rate of a
    /// program encoding video beside them, on a 2013 laptop. Once the graphics device is lost for good nothing waits.
    /// </summary>
    bool RaisesDrawing(const MCDisplay& display)
    {
        const bool held = GVSync || !GUnlimitedFrames;
        return held && display.Presenter().Kind() == MCRendererKind::Software && !display.Presenter().DeviceLost() &&
               PlaysInFront(display);
    }

    /// <summary>
    /// Port-only: while the screen isn't holding the frames (MCScreenPacing), holds the frame started at PerfStartTime
    /// as long as <paramref name="display"/>'s presenter asks, showing the frame presented ahead first; nothing while it
    /// is, or once the frame has taken that long.
    /// </summary>
    void HoldUnheldFrame(MCDisplay& display)
    {
        if (CountsPerSecond <= 0)
        {
            return;
        }

        const auto spentMs = []
        {
            return static_cast<double>(MCPort::PerformanceCounter() - PerfStartTime) * 1000.0 /
                   static_cast<double>(CountsPerSecond);
        };

        if (const double tookMs = spentMs(); display.Presenter().HoldFrameLeftMs(tookMs) <= 0.0)
        {
            display.FrameTook(tookMs);
            return;
        }

        MCFrameLog::Scope part("hold");
        display.ShowPresented();

        // Read again: the frame shown may have reached the screen again (a window restored), which holds it no more.
        const double tookMs = spentMs();
        display.FrameTook(tookMs);

        if (const double heldMs = display.Presenter().HoldFrameLeftMs(tookMs); heldMs > 0.0)
        {
            const MCFrameLog::HoldScope held;
            SDL_DelayPrecise(static_cast<uint64_t>(heldMs * 1e6));
        }
    }
}

auto DisplayDescription() -> std::string
{
    const std::shared_ptr<MCDisplay> display = HasGuiSystem() ? GuiSystem().Display() : nullptr;
    return display != nullptr ? Describe(*display) : "no display";
}

auto GuiSystem() -> MCGuiSystem&
{
    // The context's slot keeps the system: the reference outlives this pin.
    const std::shared_ptr<MCGuiSystem> gui = MCGameContext::Current().GuiSystem();
    SDL_assert(gui != nullptr);
    return *gui;
}

auto HasGuiSystem() -> bool
{
    return MCGameContext::Current().GuiSystem() != nullptr;
}

auto GpuFellBack() -> bool
{
    if (!HasGuiSystem() || GRenderer != static_cast<int>(MCRendererKind::Vulkan))
    {
        return false;
    }

    const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
    return display != nullptr && display->RendererKind() != MCRendererKind::Vulkan;
}

auto ScreenWindow() -> std::shared_ptr<MCGuiObject>
{
    return HasGuiSystem() ? GuiSystem().Screen.Pin() : nullptr;
}

auto ScreenPort() -> std::shared_ptr<MCGuiPort>
{
    return HasGuiSystem() ? GuiSystem().ScreenPixels : nullptr;
}

auto LineFont() -> std::shared_ptr<MCFont>
{
    return HasGuiSystem() ? GuiSystem().EngineFont : nullptr;
}

MCGuiSystem::MCGuiSystem()
{
    MouseTrackerCallback->SetExec(CheckMouse);
}

MCGuiSystem::~MCGuiSystem()
{
    Session.reset();
    CloseRetired();
    CloseGuiObject(Console);
    CloseGuiObject(SmackerWindow);
    Screen.reset();
    TimerManager.reset();
    FreeFonts();

    // No text field outlives the GUI.
    MCInput::SetTextInput(false);
}

auto MCGuiSystem::Width() -> int32_t
{
    return ScreenWidth;
}

auto MCGuiSystem::Height() -> int32_t
{
    return ScreenHeight;
}

auto MCGuiSystem::SetScrollRect() -> void
{
    ScrollRect.left = 1;
    ScrollRect.right = Width() - 4;
    ScrollRect.top = 1;
    ScrollRect.bottom = Height() - 4;
}

auto MCGuiSystem::MakeScreen(int32_t width, int32_t height) -> void
{
    ScreenPixels = std::make_shared<MCGuiPort>();
    ScreenPixels->InitScreen(width, height);
    Screen = MCGuiRef<MCGuiObject>::Make();
    Screen->Init(0, 0, ScreenWidth, ScreenHeight, {});
    Screen->SetDepth(-100);
    Screen->ObjectType = 1;
}

auto MCGuiSystem::LoadFonts() -> void
{
    // Row = colour, column = small, medium, large (see Fonts).
    struct FontFile
    {
        std::reference_wrapper<std::shared_ptr<MCGuiFont>> Global;
        int32_t Color;
        int32_t Size;
        std::string_view Name;
    };

    static const std::array<FontFile, 26> files = {{
        {BlackFont, 0, 0, "blkfnt.fnt"},       {RedFont, 1, 0, "red.fnt"},
        {YellowFont, 2, 0, "yellow.fnt"},      {GreenFont, 3, 0, "green.fnt"},
        {BlueFont, 4, 0, "blue.fnt"},          {GreyFont, 5, 0, "gryfnt.fnt"},
        {WhiteFont, 6, 0, "white.fnt"},        {DimFont, 7, 0, "dim.fnt"},
        {YellowDropFont, 8, 0, "yelldrp.fnt"}, {BlueDropFont, 9, 0, "bluedrp.fnt"},
        {MedBlackFont, 0, 1, "blkfnt10.fnt"},  {MedRedFont, 1, 1, "red10.fnt"},
        {MedYellowFont, 2, 1, "yellow10.fnt"}, {MedGreenFont, 3, 1, "green10.fnt"},
        {MedBlueFont, 4, 1, "blue10.fnt"},     {MedGreyFont, 5, 1, "gryfnt10.fnt"},
        {MedWhiteFont, 6, 1, "white10.fnt"},   {MedDimFont, 7, 1, "dim10.fnt"},
        {LgBlackFont, 0, 2, "blkfnt12.fnt"},   {LgRedFont, 1, 2, "red12.fnt"},
        {LgYellowFont, 2, 2, "yellow12.fnt"},  {LgGreenFont, 3, 2, "green12.fnt"},
        {LgBlueFont, 4, 2, "blue12.fnt"},      {LgGreyFont, 5, 2, "gryfnt12.fnt"},
        {LgWhiteFont, 6, 2, "white12.fnt"},    {LgDimFont, 7, 2, "dim12.fnt"},
    }};

    for (const FontFile& file : files)
    {
        _Fonts.push_back(LoadFont(file.Name));
        file.Global.get() = _Fonts.back();
        Fonts[file.Color][file.Size] = _Fonts.back();
    }

    // The drop fonts have no medium size (the small ones serve) and no large one (the original's table held null
    // there, which drew nothing: a font without letters).
    Fonts[8][1] = YellowDropFont;
    Fonts[9][1] = BlueDropFont;
    _Fonts.push_back(std::make_shared<MCGuiFont>());
    Fonts[8][2] = _Fonts.back();
    Fonts[9][2] = _Fonts.back();
    SystemFont = GreyFont;
}

auto MCGuiSystem::MakeFontsAhead() const -> void
{
    if (_Display == nullptr || !_Display->SharpScreen())
    {
        return;
    }

    // Each font once (the drop fonts serve two sizes).
    std::set<const MCGuiFont*> fonts;

    for (const std::array<std::shared_ptr<MCGuiFont>, 3>& sizes : Fonts)
    {
        for (const std::shared_ptr<MCGuiFont>& font : sizes)
        {
            if (font != nullptr && !font->FontData.Empty() && fonts.insert(font.get()).second)
            {
                MCSharpPictures::MakeFont(font->FontData.Bytes());
            }
        }
    }
}

auto MCGuiSystem::ReadMenuSetAhead() const -> void
{
    if (_Display != nullptr && _Display->SharpScreen())
    {
        MCHdArt::ReadMenuSetAhead();
    }
}

auto MCGuiSystem::FreeFonts() -> void
{
    for (std::shared_ptr<MCGuiFont>& global :
         {std::ref(SystemFont),  std::ref(BlackFont),      std::ref(GreyFont),      std::ref(WhiteFont),
          std::ref(RedFont),     std::ref(GreenFont),      std::ref(BlueFont),      std::ref(DimFont),
          std::ref(YellowFont),  std::ref(YellowDropFont), std::ref(BlueDropFont),  std::ref(MedBlackFont),
          std::ref(MedGreyFont), std::ref(MedWhiteFont),   std::ref(MedRedFont),    std::ref(MedGreenFont),
          std::ref(MedBlueFont), std::ref(MedDimFont),     std::ref(MedYellowFont), std::ref(LgBlackFont),
          std::ref(LgGreyFont),  std::ref(LgWhiteFont),    std::ref(LgRedFont),     std::ref(LgGreenFont),
          std::ref(LgBlueFont),  std::ref(LgDimFont),      std::ref(LgYellowFont)})
    {
        global.reset();
    }

    Fonts = {};
    _Fonts.clear();
}

auto MCGuiSystem::LoadCursors() -> void
{
    _CursorShapes = {};
    MCPacketFile cursorFile;

    if (cursorFile.Open(GamePath(SpritePath, "cursors", ".pak")) != 0 &&
        cursorFile.Open(GamePath(CDspritePath, "cursors", ".pak")) != 0)
    {
        Fatal(0, "Cannot find cursors.pak file");
    }

    const int32_t numCursors = cursorFile.GetNumPackets();

    if (numCursors >= static_cast<int32_t>(_CursorShapes.size()))
    {
        Fatal(-1, " Too Many cursor Shapes ");
    }

    for (int32_t i = 0; i < numCursors; i++)
    {
        cursorFile.SeekPacket(i);
        const auto size = static_cast<uint32_t>(cursorFile.GetPacketSize());
        _CursorShapes[static_cast<size_t>(i)] = MCRegisteredBlock(size, MCDataKind::Shapes);

        // An empty packet still fails, as it did when the system heap's malloc(0) returned null.
        if (_CursorShapes[static_cast<size_t>(i)].Empty())
        {
            Fatal(-1, " no RAM for cursors ");
        }

        MCShapeFile::ReadPacket(cursorFile, i, _CursorShapes[static_cast<size_t>(i)].Bytes());
    }

    cursorFile.Close();
    MCHardwareCursorPreload(_CursorShapes);
}

auto MCGuiSystem::Start(std::string_view commandLine, int16_t screenWidth, int16_t screenHeight) -> int
{
    // The window is named after the port, not the string table's title (string 0x283). Port-only (Redux HD): after the
    // release, MechCommander Redux HD (nothing finds the window by its title: MCO's launcher finds the game by its
    // process and the exe's version information).
#ifdef _DEBUG
    AppName = std::format("{} (Debug)", MCReportTitle);
#else
    AppName = std::string(MCReportTitle);
#endif
    WindowTitle = AppName;

    // The original gave up when another copy was running (a window of class "MCX", or the "MCX" file mapping),
    // registered the window class, and checked for a Pentium with CPUID; none of that applies.
    DisplayWidth = screenWidth;
    DisplayHeight = screenHeight;
    SystemInit();
    const int32_t width = static_cast<int16_t>(DisplayWidth);
    const int32_t height = static_cast<int16_t>(DisplayHeight);
    ScreenWidth = width;
    ScreenHeight = height;
    _Callbacks.clear();
    ParseCommandLine(commandLine);

    // The window is the display's, made by OpenDisplay below; the original made it here. Messages reach WindowProc
    // through the platform layer.
    MCInput::SetWindowProc(WindowProc);
    LoadFonts();

    // The engine's line font; without its file it has no letters (the original ignored the failure too).
    std::expected<std::unique_ptr<MCFont>, std::string> lineFont = MCFont::Create("font");
    EngineFont = lineFont ? std::shared_ptr<MCFont>(std::move(*lineFont)) : std::make_shared<MCFont>();

    std::expected<std::unique_ptr<MCPalette>, std::string> palette = MCPalette::Create("palette");

    if (!palette)
    {
        Fatal(0, std::format(" Unable to initialize game palette: {} ", palette.error()));
    }

    MCGameContext::Current().SetPalette(std::move(*palette));
    InitAlphaLookup(GamePalette().Colors());

    ArtFile = std::make_unique<MCPacketFile>();

    if (ArtFile->Open(GamePath(ArtPath, "art", ".pak")) != 0)
    {
        Fatal(0, "Error opening art file");
    }

    // Port-only (the workspace's SPEC-first-use.md): the interface's numbered pictures held (265 KB), so those a screen
    // shows in play (a unit icon's wounded and dead pilot) read nothing.
    ArtFile->HoldAllPackets();

    OpenDisplay();
    // Port-only: the fonts' sharp glyphs made from now, the boot their time.
    MakeFontsAhead();
    LoadCursors();
    // Port-only: the screens' HD pictures read from now, after the cursors' (which the boot waits for).
    ReadMenuSetAhead();
    MCInput::ShowCursor(false);
    CursorShape = -1;
    MouseTimerInit();

    // The screen port is sized as asked; ALockScreen gives it the display's size and pixels.
    MakeScreen(width, height);
    GamePalette().Activate();
    CountsPerSecond = MCPort::PerformanceFrequency();
    UpdateDisplay(false, false, 0, false, 0);
    AUnlockScreen();

    TimerManager = std::make_unique<MCGuiTimerManager>();
    MCGameContext::Current().SetTacticalInterface(std::make_unique<MCTacticalInterface>());
    TacticalInterface()->Init();

    Session = std::make_unique<MCGameSession>();
    SetScrollRect();
    CursorHidden = false;
    SetCurrentCursor(static_cast<MCCursorType>(0));
    SetCursorVisible(false);
    AddCallback(MouseTrackerCallback);
    return 0;
}

auto MCGuiSystem::Stop() -> void
{
    DestroyAllFitFiles(SaveTempPath);
    // The temp folder is this process's own (temp\<pid>\, see SystemInit): it goes with its files.
    MCFileSystem::RemoveDirectory(SaveTempPath);
    RemoveCallback(*MouseTrackerCallback);

    if (Mission() != nullptr)
    {
        // Port-only (Redux HD): a game stopped at a mission's results goes nowhere after them: its win is saved already
        // (MCMission::ShowEnd). With no fade (CanFade).
        _Stopping = true;
        Mission()->StopAtResults();
        _Stopping = false;
    }

    Session.reset();

    if (MultiPlayer() != nullptr)
    {
        MCGameContext::Current().SetMultiPlayer(nullptr);
    }

    MouseTimerKill();
    MCSoundRenderer::Uninstall();
    MCInput::ShowCursor(true);
    CloseDisplay();
    MCInput::ClipCursor(std::nullopt);
    SetCurrentObject({});
    StartupPakFile.clear();
    MCGameContext::Current().SetTacticalInterface(nullptr);

    // The screen's last windows (the original left a version box or a movie window still open to its assert).
    CloseRetired();
    CloseGuiObject(Console);

    if (SmackerWindow != nullptr)
    {
        CloseMovie();
    }

    Screen.reset();
    ScreenPixels.reset();
    MCGameContext::Current().SetPalette(nullptr);
    ArtFile.reset();
    FreeFonts();
    EngineFont.reset();
    TimerManager.reset();

    // The cursor shapes went with the system heap in the original.
    _CursorShapes = {};
}

auto MCGuiSystem::StartSmackerMovie(std::string_view fileName) -> int32_t
{
    std::unique_ptr<MCSmackTag> movie = SmackOpen(std::string(fileName).c_str(), 0xfe000, -1);

    if (movie == nullptr)
    {
        return static_cast<int32_t>(0xddddd002);
    }

    // A window of the movie's size, centred on the screen.
    const int32_t movieWidth = movie->Player->Width();
    const int32_t movieHeight = movie->Player->Height();
    auto window = ScreenWindow()->TryCreateChild<MCGuiSmackerWindow>(
        [&](MCGuiSmackerWindow& made)
        {
            MCGuiObject& windowObject = made;
            int32_t result = windowObject.Init(static_cast<int32_t>(static_cast<uint32_t>(Width() - movieWidth) >> 1),
                                               static_cast<int32_t>(static_cast<uint32_t>(Height() - movieHeight) >> 1),
                                               movieWidth, movieHeight, "Movie Time");

            if (result != 0)
            {
                return result;
            }

            result = made.StartSmackerMovie(std::move(movie), true);

            if (result != 0)
            {
                return result;
            }

            made.SetDepth(100);
            return 0;
        });

    if (!window)
    {
        return window.error();
    }

    SmackerWindow = *window;
    SmackerWindow->Draw();
    return 0;
}

auto MCGuiSystem::CloseMovie() -> void
{
    if (SmackerWindow != nullptr)
    {
        SmackerWindow->EndSmackerMovie();
        SmackerWindow.reset();
    }
}

namespace
{
    /// <summary>The counts the original took for a frame that took none (1e-4 as a float).</summary>
    constexpr double NoFrameCounts = 9.999999747378752e-05;
}

double MCFrameCounts(int64_t start, int64_t stop)
{
    // OB-062 (fixed): the original split the counters in 32-bit halves, took the low halves' difference as a signed
    // 32-bit number (which carries already) and added the high halves' difference times 2^32 on top, so a frame across
    // a carry into the high half counted 2^32 too many: it read as longer than 0.25 s and was clamped to that, the world
    // moving a quarter second in one frame. On a 24 MHz counter (Apple silicon's) that was once every 179 s; on Windows'
    // 10 MHz, every 7 minutes.
    const auto counts = static_cast<double>(stop - start);
    return counts == 0.0 ? NoFrameCounts : counts;
}

auto MCGuiSystem::PumpMessages() -> bool
{
    bool held = false;
    const bool goesOn = MCInput::PumpMessages(
        [&held]
        {
            held = true;

            if (Mission() != nullptr)
            {
                Mission()->TendNetwork();
            }
        });

    // Port-only (Redux HD): the player's own hold of the window (its title bar, an edge, its menu) is no freeze.
    if (held)
    {
        MCTelemetry::Unseen();
    }

    return goesOn;
}

auto MCGuiSystem::ReportFrame() -> void
{
    if ((_Display == nullptr || _Display->Seen()) && !BattleStandsStill())
    {
        MCTelemetry::Frame();
    }
    else
    {
        MCTelemetry::Unseen();
    }
}

auto MCGuiSystem::RunFrameCallbacks(bool includeAdded) -> void
{
    CloseRetired();

    // OB-296 (fixed): in the original's array, a callback removed while they ran moved the later ones down, and the next
    // one waited a frame: a frame whose last timer went off played no turn of the battle, if no timer of the interface's
    // was there. One removed leaves its place empty until they have all run.
    const size_t count = _Callbacks.size();
    _CallbacksRunning++;
    // Port-only (SPEC-menus.md's stages 1 and 2): a change of screen's work for the frame, before its logic; a callback
    // it adds runs from the next frame, as one added by a callback.
    MCScreenChange::Tend();
    MCScreenFlow::Tend();
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a co-op host's own seat, changed by the
    // last frame's planning actions, sent to the guests (its lists read again) before the screens keep their lists up.
    MCPlanningActions::Tend();
    // Port-only (Redux HD; the workspace's SPEC-mission-save.md): a quick save written, said on the battlefield.
    MCQuickSave::Tend();
    // Port-only (Redux HD): the player's frame log: its time shown, its end, and one that waits to be sent.
    MCFrameRecording::Tend(InBattle());
    // Port-only (SPEC-menus.md, the remade screens): the screens shown, their lists kept up and their jobs moved along.
    MCRmlFlow::Tend();
    // Port-only (SPEC-menus.md, "In the room"): a host's goodbye to its room, which goes on after its game has gone (a
    // way back to the main menu drops it): every frame, with a game or none.
    MCSessionManager::PumpGoodbye();

    for (size_t i = 0; i < (includeAdded ? _Callbacks.size() : count); i++)
    {
        if (i < _Callbacks.size())
        {
            MCGuiCallback::Run(_Callbacks[i]);
        }
    }

    if (--_CallbacksRunning == 0)
    {
        std::erase_if(_Callbacks, [](const std::weak_ptr<MCGuiCallback>& callback) { return callback.expired(); });
    }

    // Port-only (Redux HD): a touchpad's taps heard with a key held, on the battlefield: not in a menu over it. After the
    // callbacks: one may have ended the battle, or given the chat the keyboard.
    MCTouchpadTaps::Tend(InBattle() && !LoadingScreenUp && !MCInput::LayerShowsScreen());
}

auto MCGuiSystem::Run() -> void
{
    for (int32_t i = 0; i < ScreenWindow()->NumberOfChildren(); i++)
    {
        if (const std::shared_ptr<MCGuiObject> child = ScreenWindow()->Child(i); child != nullptr)
        {
            child->Draw();
        }
    }

    UpdateDisplay(false, false, 0, false, 0);
    bool quit = false;

    // Port-only (Redux HD): a benchmark, a map's trial or its preview leaves the player's settings alone.
    if (_Display != nullptr && _Display->Presenter().IsDirect3D9() && !MCBenchmark::Running() &&
        !MCMapTrial::Running() && !MCPreviewMap::Running())
    {
        TurnVSyncOffOnce();
    }

    // Port-only: however the loop ends (a quit from inside a frame is thrown: MCGameQuit), the game's thread goes on as
    // it was.
    struct MCLowered
    {
        explicit MCLowered(MCGuiSystem& system) : System(system) {}
        MCLowered(const MCLowered&) = delete;
        MCLowered& operator=(const MCLowered&) = delete;
        ~MCLowered() { System.SetDrawingRaised(false); }

        MCGuiSystem& System;
    } const lowered(*this);

    do
    {
        PerfStartTime = MCPort::PerformanceCounter();
        MCFrameLog::NextFrame(MCFrameLog::Enabled() && _Display != nullptr ? FrameLogRefresh(*_Display) : 0.0, GVSync);
        // Port-only (HD weather's snow): whether the last frame threw the weather's pieces.
        const bool drewWeather = MCWeather::TakeSnowDrawn();

        // Port (personal): the reports' frame times, with the share of the weather's pieces thrown, and their
        // server's replies (main/MCTelemetry.h).
        if (drewWeather)
        {
            MCTelemetry::WeatherDrawn(MCWeatherPacing::Share());
        }

        ReportFrame();

        // Port (personal): the updater's content work, done on a thread of its own (main/MCUpdater.h); its downloads
        // wait while a match's mission plays, and while a benchmark or a map's preview runs (Redux HD,
        // main/MCBenchmark.h, main/MCPreviewMap.h).
        MCUpdater::PauseWork((MultiPlayer() != nullptr && MultiPlayer()->InMission) || MCBenchmark::Running() ||
                             MCPreviewMap::Running());
        MCUpdater::Frame();

        // Port-only (Redux HD): a host's closed session keeps its joiners' links open until they've read that it ends,
        // after the session has gone (MCSessionManager::PumpClosed).
        if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
            game != nullptr && game->SessionManager != nullptr)
        {
            game->SessionManager->PumpClosed();
        }

        // Port-only (HD weather's snow): the frames' pace, which a machine that can't keep up thins it by.
        MCWeatherPacing::Frame(drewWeather);

        // The PeekMessage / TranslateMessage / DispatchMessage loop, which stopped at WM_QUIT.
        if (MCFrameLog::Scope pump("pump"); !PumpMessages())
        {
            quit = true;
        }

        // After the window's messages: the focus one of them took away lowers it before the wait below.
        SetDrawingRaised(_Display != nullptr && RaisesDrawing(*_Display));

        if (ApplicationActive)
        {
            if (SmackerWindow == nullptr)
            {
                MCFrameLog::Scope logic("logic");
                RunFrameCallbacks();
            }
            else
            {
                // Port-only (Redux HD): a full-screen movie runs no callbacks: the player's frame log still ends at its
                // time, and none is sent meanwhile.
                constexpr bool SendsNone = true;
                MCFrameRecording::Tend(SendsNone);
            }

            int32_t staticNoise = 0;
            int32_t noiseChance = 0;

            if (Scenario() != nullptr)
            {
                staticNoise = Scenario()->StartingUp;
                noiseChance = Scenario()->StartUpCountdown;
            }

            // Port-only: the frame may be shown after UpdateDisplay returns, drawn on the presenter's thread while the
            // next frame's logic runs (MCFramesAhead).
            const MCFramesAhead ahead;
            UpdateDisplay(TakeScreenShot, staticNoise, noiseChance, false, 0);
            TakeScreenShot = false;
        }
        else if (!quit)
        {
            // Port-only: the last frame presented ahead is shown before the wait for the window's events.
            if (_Display != nullptr)
            {
                _Display->ShowPresented();
            }

            MCInput::WaitMessage(-1);
            // Port (personal): the wait while the game wasn't the active window isn't play for the reports.
            MCTelemetry::Unseen();
            // Port fix: nor a frame's length: the battle took up to a quarter second of it as played at once, as the
            // player came back. The next frame goes on by the last one's.
            continue;
        }
        else
        {
            // Quitting while inactive: close the movie and the feature screen.
            CloseMovie();
            CloseGuiObject(FeatureScreen);
            FeatureScreen.reset();
        }

        // Port-only: a frame the screen isn't holding (MCScreenPacing: the window covered or its Space sliding away
        // behind a game that keeps running, a screen that stopped taking the frames shown) is held here, to its share
        // of a refresh from the frame's start, so the game neither spins nor waits on the screen; the frame presented
        // ahead is shown first, as before the 15 fps lock's sleep. Redux HD: without vsync, until the next may start, one
        // a refresh.
        // A map's trial (main/MCMapTrial.h) has no screen to share: it's never held.
        if (ApplicationActive && !quit && _Display != nullptr && !MCMapTrial::Running())
        {
            HoldUnheldFrame(*_Display);
        }

        PerfStopTime = MCPort::PerformanceCounter();

        // The frame's length (MCFrameCounts: OB-062).
        PrevStart = PerfStartTime;
        const double elapsed = MCFrameCounts(PerfStartTime, PerfStopTime);
        const auto countsPerSecond = static_cast<double>(CountsPerSecond);
        FrameLength = static_cast<float>(elapsed / countsPerSecond);
        FrameRate = static_cast<float>(countsPerSecond / elapsed);

        if (FrameLength > 0.25f)
        {
            FrameLength = 0.25f;
        }

        if (FrameRate < 4.0f)
        {
            FrameRate = 4.0f;
        }

        if (LockFrameRate)
        {
            const int32_t wait = static_cast<int32_t>(67.0f - FrameLength * 1000.0f);

            if (wait > 0)
            {
                // Port-only: the frame presented ahead is shown before the sleep.
                if (_Display != nullptr)
                {
                    _Display->ShowPresented();
                }

                const MCFrameLog::HoldScope held;
                std::this_thread::sleep_for(std::chrono::milliseconds(wait));
                FrameLength = 0.06666667f;
                FrameRate = 15.0f;
            }
        }
    } while (!quit);

    // Port-only: the last frame presented ahead is shown before the game goes on.
    if (_Display != nullptr)
    {
        _Display->ShowPresented();
    }

    // Port-only: a quick save asked for while another was being written begins at a frame's start, of which there are no
    // more: both are written before the game closes.
    MCQuickSave::Finish();
    MCFrameRecording::Stop();
}

auto MCGuiSystem::TurnVSyncOffOnce() -> void
{
    if (Direct3D9VSyncOff)
    {
        return;
    }

    Direct3D9VSyncOff = true;
    SDL_Log("MCGuiSystem: Direct3D 9 shows the game: VSync goes off, once");
    SetVSync(false);
    SavePrefs();
}

auto MCGuiSystem::SetDrawingRaised(bool raised) -> void
{
    if (raised == _DrawingRaised)
    {
        // Lowering the system refused is asked for again, until it takes it (nothing to do once it has).
        MCFollowDrawingThreads();
        return;
    }

    _DrawingRaised = raised;
    const MCThreadPriority before = MCSystemThreadPriority();

    if (!MCRaiseDrawingThreads(raised))
    {
        SDL_Log("MCGuiSystem: could not %s the game's thread's priority; it runs as it was",
                raised ? "raise" : "lower");
    }

    if (MCSystemThreadPriority() != before)
    {
        MCFrameLog::Note(raised ? "drawing threads: a step up" : "drawing threads: as they were");
    }
}

auto MCGuiSystem::AddCallback(std::weak_ptr<MCGuiCallback> callback) -> int32_t
{
    if (callback.expired())
    {
        return 2;
    }

    _Callbacks.push_back(std::move(callback));
    return 0;
}

auto MCGuiSystem::RemoveCallback(const MCGuiCallback& callback) -> int32_t
{
    const auto found = std::ranges::find_if(_Callbacks, [&](const std::weak_ptr<MCGuiCallback>& listed)
                                            { return listed.lock().get() == &callback; });

    if (found == _Callbacks.end())
    {
        return 1;
    }

    if (_CallbacksRunning > 0)
    {
        found->reset();
        return 0;
    }

    _Callbacks.erase(found);
    return 0;
}

auto MCGuiSystem::RunsBefore(const MCGuiCallback& first, const MCGuiCallback& second) const -> bool
{
    const auto place = [this](const MCGuiCallback& callback)
    {
        return std::ranges::find_if(_Callbacks, [&](const std::weak_ptr<MCGuiCallback>& listed)
                                    { return listed.lock().get() == &callback; });
    };

    return place(first) < place(second);
}

auto MCGuiSystem::RunLast(const std::shared_ptr<MCGuiCallback>& callback) -> void
{
    if (RemoveCallback(*callback) == 0)
    {
        AddCallback(callback);
    }
}

auto MCGuiSystem::SetModalObject(MCGuiObject& obj) -> void
{
    Modal = obj.weak_from_this();
    obj.BringToFront(false);
}

auto MCGuiSystem::ClearModal() -> void
{
    Modal.reset();
}

auto MCGuiSystem::Grab(std::weak_ptr<MCGuiObject> obj) -> void
{
    Grabbed = std::move(obj);
    MCInput::SetCapture();
}

auto MCGuiSystem::SetText(std::weak_ptr<MCGuiObject> obj) -> void
{
    if (!TextFocus.expired())
    {
        ReleaseText();
    }

    TextFocus = obj;
    MCInput::SetTextInput(!TextFocus.expired(),
                          [obj](std::string_view text)
                          {
                              const std::shared_ptr<MCGuiObject> field = obj.lock();
                              return field != nullptr && field->TakeText(text);
                          });

    if (const std::shared_ptr<MCGuiObject> holder = obj.lock(); holder != nullptr)
    {
        MCGuiEvent event;
        event.Type = MCGuiEventType::Focus;
        event.Target = holder;
        event.Data = 7;
        holder->HandleEvent(event);
    }
}

auto MCGuiSystem::SetCurrentObject(std::weak_ptr<MCGuiObject> obj) -> void
{
    Current = std::move(obj);
}

auto MCGuiSystem::Release() -> void
{
    Grabbed.reset();
    MCInput::ReleaseCapture();
}

auto MCGuiSystem::ReleaseText() -> void
{
    if (const std::shared_ptr<MCGuiObject> holder = TextFocus.lock(); holder != nullptr)
    {
        MCGuiEvent event;
        event.Type = MCGuiEventType::Focus;
        event.Data = 8;
        event.Target = holder;
        holder->HandleEvent(event);
    }

    TextFocus.reset();
    MCInput::SetTextInput(false);
}

auto MCGuiSystem::LetGo(MCGuiObject& obj) -> void
{
    if (MCRefersTo(Grabbed, obj))
    {
        Release();
    }

    if (MCRefersTo(TextFocus, obj))
    {
        // The holder hears that it lost the focus, as it did when it destroyed itself (its last share may be gone).
        MCGuiEvent event;
        event.Type = MCGuiEventType::Focus;
        event.Data = 8;
        event.Target = TextFocus;
        obj.HandleEvent(event);
        TextFocus.reset();
        MCInput::SetTextInput(false);
    }

    if (MCRefersTo(Modal, obj))
    {
        ClearModal();
    }

    if (MCRefersTo(Current, obj))
    {
        const std::shared_ptr<MCGuiObject> screen = ScreenWindow();
        const MCPoint cursor = MCInput::GetCursorPos();
        SetCurrentObject(screen != nullptr && screen.get() != &obj ? screen->FindObject(cursor.x, cursor.y) : nullptr);
    }
}

auto MCGuiSystem::AddTimer(std::weak_ptr<MCGuiObject> target, int16_t id, int32_t interval, int32_t eventType,
                           int32_t eventData, bool useScenarioTime) const -> int32_t
{
    MCMouseThreadLock lock;
    return TimerManager->AddTimer(std::move(target), id, static_cast<uint32_t>(interval), eventType, eventData,
                                  useScenarioTime);
}

auto MCGuiSystem::AddUniqueTimer(std::weak_ptr<MCGuiObject> target, int16_t id, int32_t interval, int32_t eventType,
                                 int32_t eventData, bool useScenarioTime) const -> int32_t
{
    MCMouseThreadLock lock;
    return TimerManager->AddUniqueTimer(std::move(target), id, static_cast<uint32_t>(interval), eventType, eventData,
                                        useScenarioTime);
}

auto MCGuiSystem::RemoveTimer(const MCGuiObject& target, int16_t id) const -> void
{
    if (TimerManager != nullptr)
    {
        MCMouseThreadLock lock;
        TimerManager->RemoveTimer(target, id);
    }
}

auto MCGuiSystem::RemoveTimers(const MCGuiObject& target) const -> void
{
    if (TimerManager != nullptr)
    {
        MCMouseThreadLock lock;
        TimerManager->RemoveTimers(target);
    }
}

auto MCGuiSystem::HandOver(const MCGuiObject& from, const std::weak_ptr<MCGuiObject>& to) -> void
{
    if (TimerManager != nullptr)
    {
        MCMouseThreadLock lock;
        TimerManager->HandTimersOver(from, to);
    }

    if (HasText(from))
    {
        TextFocus = to;
    }
}

auto MCGuiSystem::SetCurrentCursor(MCCursorType cursor) -> void
{
    if (CursorHidden)
    {
        return;
    }

    CurrentCursor = cursor;
    CursorShape = static_cast<int32_t>(cursor);

    // 0xf..0x11 are offset by the interface's cursor set; 0x12 is shape 1.
    switch (static_cast<int32_t>(cursor))
    {
        case 0xf:
        {
            if (TacticalInterface() != nullptr)
            {
                CursorShape = TacticalInterface()->CursorOffset + 0xf;
            }
            break;
        }
        case 0x10:
        {
            if (TacticalInterface() != nullptr)
            {
                CursorShape = TacticalInterface()->CursorOffset + 0x2f;
            }
            break;
        }
        case 0x11:
        {
            if (TacticalInterface() != nullptr)
            {
                CursorShape = TacticalInterface()->CursorOffset + 0x4f;
            }
            break;
        }
        case 0x12:
            CursorShape = 1;
            break;
    }
}

auto MCGuiSystem::SetCursorVisible(bool show) -> void
{
    if (show)
    {
        CursorHidden = false;
        SetCurrentCursor(static_cast<MCCursorType>(0));
        return;
    }

    CursorShape = -1;
    CursorHidden = true;
}

auto MCGuiSystem::Retire(MCGuiHandle<MCGuiObject> object) -> void
{
    if (object == nullptr)
    {
        return;
    }

    // Hidden now, so it is no longer drawn or found by the mouse, as the original's taken off the screen.
    object->ShowGuiWindow(false);
    _Retired.push_back(std::move(object));
}

auto MCGuiSystem::CloseRetired() -> void
{
    // Taken out first: closing one may retire another.
    const std::vector<MCGuiHandle<MCGuiObject>> retired = std::exchange(_Retired, {});

    for (const MCGuiHandle<MCGuiObject>& object : retired)
    {
        CloseGuiObject(object);
    }
}

// The screen as a whole.

auto ARedrawScreen() -> void
{
    const std::shared_ptr<MCGuiObject> screen = ScreenWindow();

    for (int32_t i = 0; i < screen->NumberOfChildren(); i++)
    {
        if (const std::shared_ptr<MCGuiObject> child = screen->Child(i); child != nullptr)
        {
            child->Draw();
        }
    }
}

namespace
{
    /// <summary>Set while the screen port shows the display's buffer (ALockScreen).</summary>
    bool ScreenLocked = false;
}

auto ALockScreen() -> int32_t
{
    if (!ScreenLocked)
    {
        ScreenLocked = true;
        // The original locked the DirectDraw back surface here in 16-bit full screen and drew straight into it; the
        // port's screen is always 8-bit, so the screen port always shows the display's buffer.
        const std::shared_ptr<MCGuiPort> port = ScreenPort();
        port->Resize(GWidth, GHeight);
        const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
        port->Bitmap().Pixels = display != nullptr ? display->Screen().Pixels : nullptr;
    }

    return 0;
}

auto AUnlockScreen() -> int32_t
{
    // Unlocking the 16-bit full-screen surface is gone with it (see ALockScreen).
    ScreenLocked = false;
    return 0;
}

auto APostMessage(MCGuiObject& obj, int32_t message) -> void
{
    MCGuiEvent event;
    event.Type = message;
    obj.HandleEvent(event);
}

auto APostMessage(std::weak_ptr<MCGuiObject> obj, int32_t message) -> void
{
    if (const std::shared_ptr<MCGuiObject> target = obj.lock(); target != nullptr)
    {
        APostMessage(*target, message);
    }
}
