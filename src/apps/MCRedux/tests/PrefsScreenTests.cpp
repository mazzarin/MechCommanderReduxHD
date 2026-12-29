#include "stdafx.h"
#include "GuiTree.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "../MCTouchpadWatch.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "camera/MCViewWindow.h"
#include "gui/MCFloatHelp.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiInput.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTitleWindow.h"
#include "gui/MCHardwareCursor.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCRangeRings.h"
#include "iface/MCTacticalInterface.h"
#include "iface/MCTouchpadNotice.h"
#include "iface/MCTouchpadTaps.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPauseScreen.h"
#include "logistics/MCPrefsScreen.h"
#include "logistics/MCQuestionWindow.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlKit.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCPrefs.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "main/MCSystemConfig.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCGameObject.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectList.h"
#include "object/MCObjectSystem.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "save/MCQuickSave.h"
#include "sound/MCHdAudio.h"
#include "terrain/MCArtilleryButton.h"
#include "terrain/MCTacticalMap.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlScreen.h"
#include "update/MCUpdateDisk.h"

#include <RmlUi/Core/Box.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <condition_variable>
#include <fstream>

// Port-only (SPEC-menus.md's stage 6): Preferences remade, opened from the main menu through the screens' flow and from
// the pause in a mission; its sections at the players' windows, from the keys and the mouse; CONTROLS' boxes; the
// pause over the battlefield and its ways out.

namespace
{
    using MCScreenFlow::MCScreenId;
    using MCSettingsModel::MCSection;

    /// <summary>A test frame's length: the game's pace.</summary>
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>The most frames a change of screen, or a mission's start or end, may take (20 seconds).</summary>
    constexpr int32_t MostFrames = 300;
    /// <summary>Frames a change takes to show (the menus' layout, then the presenter's frame).</summary>
    constexpr int32_t SettleFrames = 3;
    /// <summary>A held key's repeats in a test: a second's worth at Windows' default rate.</summary>
    constexpr int32_t HeldKeyRepeats = 30;

    /// <summary>The look's classes (ui/look.rcss, ui/prefs.rcss).</summary>
    constexpr const char* HeldClass = "held";
    constexpr const char* HiddenClass = "hidden";
    constexpr const char* OffClass = "off";

    /// <summary>The words a held row's line gives in a mission (logistics/MCSettingsModel).</summary>
    constexpr std::string_view NotInMission = "Not in a mission.";
    constexpr std::string_view BetweenMissions = "Between missions.";

    /// <summary>A mission's result at most this is lost (above it, won: MCTestGame::ReachFirstResults).</summary>
    constexpr uint32_t MostLostResult = 3;
    /// <summary>The result a player who leaves a match gets (1998's "EXIT MULTIPLAYER?" box's).</summary>
    constexpr uint32_t LeftMatchResult = 3;

    /// <summary>The scan code (set 1) of the left Alt key, bound alone.</summary>
    constexpr int16_t LeftAltScanCode = 0x38;

    struct MCWindowSize
    {
        int32_t Width;
        int32_t Height;
    };

    /// <summary>The windows the players' reports name (MenuUiTests.cpp's, 90 days to 19 Nov).</summary>
    constexpr std::array<MCWindowSize, 16> PlayersWindows = {{
        {640, 480},
        {1280, 960},
        {1366, 768},
        {1440, 900},
        {1600, 900},
        {1920, 1080},
        {1920, 1200},
        {2560, 1440},
        {2560, 1920},
        {3440, 1440},
        {3456, 2168},
        {3600, 2024},
        {3600, 2260},
        {3840, 1600},
        {3840, 2160},
        {3840, 2410},
    }};

    /// <summary>A remade screen's recorded frames' windows (SPEC-menus.md, "Testing"): 4:3, 16:9 and 5:4.</summary>
    constexpr std::array<MCWindowSize, 3> FrameWindows = {{{640, 480}, {1280, 720}, {1280, 1024}}};

    void RunFrames(int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>MCTestGame::RunWhileChanging, at these tests' frames.</summary>
    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(FrameSeconds);
    }

    std::vector<MCScreenId> StackNow()
    {
        const std::span<const MCScreenId> stack = MCScreenFlow::Stack();
        return {stack.begin(), stack.end()};
    }

    /// <summary>The window made <paramref name="width"/> x <paramref name="height"/> pixels (in points on a dense screen).</summary>
    bool SetWindowPixels(int width, int height)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        SDL_SetWindowSize(&window, static_cast<int>(std::lround(static_cast<float>(width) / density)),
                          static_cast<int>(std::lround(static_cast<float>(height) / density)));
        SDL_SyncWindow(&window);
        int pixelWidth = 0;
        int pixelHeight = 0;
        SDL_GetWindowSizeInPixels(&window, &pixelWidth, &pixelHeight);
        return pixelWidth == width && pixelHeight == height;
    }

    MCRmlMenus& Menus()
    {
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        REQUIRE(menus.has_value());
        return menus->get();
    }

    Rml::Element& Find(const MCRmlScreen& screen, const std::string& id)
    {
        Rml::Element* element = MCRemadeTest::Find(screen, id);

        if (element == nullptr)
        {
            FAIL("the screen has no #" + id);
        }

        return *element;
    }

    /// <summary>The words <paramref name="stepper"/> shows between its arrows.</summary>
    std::string StepWords(Rml::Element& stepper)
    {
        Rml::ElementList parts;
        stepper.GetElementsByClassName(parts, "step-value");
        return parts.size() == 1 ? parts.front()->GetInnerRML() : std::string();
    }

    /// <summary>A mouse event at window pixel (<paramref name="x"/>, <paramref name="y"/>) as SDL sends it, then a frame.</summary>
    void SendMouse(SDL_EventType type, float x, float y, uint8_t button = SDL_BUTTON_LEFT)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        SDL_Event event{};
        event.type = type;

        if (type == SDL_EVENT_MOUSE_MOTION)
        {
            event.motion.windowID = SDL_GetWindowID(&window);
            event.motion.x = x / density;
            event.motion.y = y / density;
        }
        else
        {
            event.button.windowID = SDL_GetWindowID(&window);
            event.button.button = button;
            event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.clicks = 1;
            event.button.x = x / density;
            event.button.y = y / density;
        }

        MCInput::HandleEvent(event);
        MCTestGame::RunFrame(FrameSeconds);
    }

    /// <summary>A player's click (<paramref name="button"/>) in the middle of <paramref name="element"/>.</summary>
    void ClickOn(Rml::Element& element, uint8_t button = SDL_BUTTON_LEFT)
    {
        if (!element.IsVisible(true))
        {
            FAIL("#" + element.GetId() + " isn't shown to click");
        }

        const Rml::Vector2f middle =
            element.GetAbsoluteOffset(Rml::BoxArea::Border) + element.GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
        SendMouse(SDL_EVENT_MOUSE_MOTION, middle.x, middle.y);
        SendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, middle.x, middle.y, button);
        SendMouse(SDL_EVENT_MOUSE_BUTTON_UP, middle.x, middle.y, button);
    }

    /// <summary>
    /// What is wrong with <paramref name="layer"/>'s shown documents at the window: boxes outside it or spilling, and
    /// texts under the floor or without their contrast at the layer's unit; empty: nothing.
    /// </summary>
    std::string Problems(const MCRmlLayer& layer)
    {
        return MCRmlChecks::BoxProblems(layer.Context()) + MCRmlChecks::Illegible(layer.Context(), layer.Unit()) +
               MCRmlChecks::RhythmProblems(layer.Context(), layer.Unit());
    }

    /// <summary><paramref name="words"/> in lower case (a section's name in a picture's name).</summary>
    std::string Lower(std::string_view words)
    {
        std::string lower(words);
        std::ranges::transform(lower, lower.begin(),
                               [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        return lower;
    }

    /// <summary>Preferences opened from the main menu through the flow (its button's way); the screen.</summary>
    std::shared_ptr<MCPrefsScreen> OpenPreferences()
    {
        MCScreenFlow::Open(MCMenuScreens::Preferences());
        RunWhileChanging();
        const std::vector<MCScreenId> stack = {MCMenuScreens::Main(), MCMenuScreens::Preferences()};
        CHECK(StackNow() == stack);
        std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OnTop<MCPrefsScreen>();
        REQUIRE(prefs != nullptr);
        CHECK(prefs->Place() == MCPrefsScreen::MCPlace::Menus);
        CHECK(!MCMainMenuScreens::Shown(MCMainPanel::Main));
        return prefs;
    }

    /// <summary>Escape pressed and let go, as the player does it.</summary>
    void PressEscape()
    {
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    }

    /// <summary>Back on the main menu, nothing over it, the main menu alone on the stack.</summary>
    void CheckOnMainMenu()
    {
        RunWhileChanging();
        CHECK(StackNow() == std::vector{MCMenuScreens::Main()});
        CHECK(MCMenuScreens::Top() == MCMenuScreens::Main());
        CHECK(MCMainMenuScreens::MainOnTop());
    }

    /// <summary>A campaign's first mission up and past its start, so Escape reaches the battle's own keys.</summary>
    void StartBattle()
    {
        GRenderer = static_cast<int>(MCRendererKind::Software);
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());

        for (int32_t frame = 0; frame < MostFrames && Turn <= Scenario()->StartUpTurns; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(Turn > Scenario()->StartUpTurns);
    }

    std::shared_ptr<MCPauseScreen> ThePause()
    {
        return MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission);
    }

    /// <summary>Single player's ABORT MISSION's question, in its words; none when it isn't up.</summary>
    std::shared_ptr<MCQuestionWindow> AbortQuestion()
    {
        const std::shared_ptr<MCQuestionWindow> question =
            MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission);

        if (question != nullptr)
        {
            CHECK_EQ(Find(*question, "heading").GetInnerRML(), "Abort the mission?");
            CHECK_EQ(Find(*question, "yes").GetInnerRML(), "Abort");
        }

        return question;
    }
}

/// <summary>
/// The main menu's PREFERENCES opens the remade Preferences through the screens' flow (the old main menu under it):
/// each section laid out with nothing spilling or cut, and every text over the floor and its contrast, at every window
/// the players' reports name; Escape goes back to the main menu. With <c>--shots</c> each section is saved at the
/// recorded frames' windows.
/// </summary>
TEST_CASE_ISOLATED("game: Preferences opens through the flow and reads in every section at the players' windows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
    const MCRmlLayer& layer = Menus().Menus();

    for (const MCWindowSize& window : PlayersWindows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));
        const bool recorded =
            std::ranges::any_of(FrameWindows, [&window](const MCWindowSize& frame)
                                { return frame.Width == window.Width && frame.Height == window.Height; });

        for (const MCSection section : MCSettingsModel::Sections)
        {
            prefs->ShowSection(section);
            RunFrames(SettleFrames);
            const std::string where =
                std::format("{}x{}, {}: ", window.Width, window.Height, MCSettingsModel::SectionName(section));
            CHECK_EQ(where + Problems(layer), where);

            if (recorded)
            {
                MCScreenInput::SaveWindowShot(std::format(
                    "prefs_{}_{}x{}", Lower(MCSettingsModel::SectionName(section)), window.Width, window.Height));
            }
        }
    }

    for (const MCWindowSize& window : FrameWindows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));
        RunFrames(SettleFrames);
        CHECK_EQ(Problems(layer), "");
    }

    // WEATHER says what it changes (Redux HD 0.9.1), where the renderer draws it (here: "Needs Vulkan.").
    const std::span<const MCSettingsModel::MCSetting> all = MCSettingsModel::All();
    const auto weather = std::ranges::find(all, "weather", &MCSettingsModel::MCSetting::Id);
    REQUIRE(weather != all.end());
    REQUIRE(weather->Line != nullptr);
    CHECK_EQ(weather->Line(), "Changes only how the weather looks.");
    PressEscape();
    CheckOnMainMenu();
}

/// <summary>
/// From the keys: Q and E change section (round from the last to the first), Down moves the focus to the next row, Right
/// changes the row's setting at once; Escape puts back what Preferences opened with. ACCEPT (clicked) keeps a change.
/// </summary>
TEST_CASE_ISOLATED("game: Preferences from the keys: sections, rows, Escape puts back, ACCEPT keeps")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    const int scrollSpeed = GScrollSpeed;
    {
        const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
        CHECK(prefs->Section() == MCSection::Game);
        MCScreenInput::RealKey(SDL_SCANCODE_E);
        CHECK(prefs->Section() == MCSection::Display);
        MCScreenInput::RealKey(SDL_SCANCODE_Q);
        MCScreenInput::RealKey(SDL_SCANCODE_Q);
        CHECK(prefs->Section() == MCSettingsModel::Sections.back());
        MCScreenInput::RealKey(SDL_SCANCODE_E);
        MCScreenInput::RealKey(SDL_SCANCODE_E);
        CHECK(prefs->Section() == MCSection::Display);

        // Up from RENDERER goes to the row above (the arrows stay in the rows), Tab from the section's last row (FRAME LOG)
        // to the buttons at the foot, and Right on the scroll speed's stepper changes it as it moves.
        Rml::Element& speed = Find(*prefs, "scroll-speed");
        Find(*prefs, "renderer").Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_UP);
        CHECK(Menus().Menus().Context().GetFocusElement() == &Find(*prefs, "vsync"));
        Find(*prefs, "frame-log").Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_TAB);
        CHECK(Menus().Menus().Context().GetFocusElement() == &Find(*prefs, "cancel"));
        const std::string speedWords = StepWords(speed);
        CHECK(!speedWords.empty());
        speed.Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
        CHECK(GScrollSpeed != scrollSpeed);
        CHECK(!StepWords(speed).empty());
        CHECK(StepWords(speed) != speedWords);
        PressEscape();
        CheckOnMainMenu();
        CHECK_EQ(GScrollSpeed, scrollSpeed);
    }

    const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
    prefs->ShowSection(MCSection::Display);
    RunFrames(SettleFrames);
    Find(*prefs, "scroll-speed").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    const int changed = GScrollSpeed;
    CHECK(changed != scrollSpeed);
    ClickOn(Find(*prefs, "accept"));
    CheckOnMainMenu();
    CHECK_EQ(GScrollSpeed, changed);
}

namespace
{
    /// <summary>The settings file as written, every save asked for ended.</summary>
    std::string WrittenPrefs()
    {
        FinishPrefsWrites();
        std::ifstream file(MCTestGame::PrefsPath(), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    /// <summary>Whether the settings file keeps full screen on (PREFS' DirectDraw, written only when not the default).</summary>
    bool KeptFullScreen()
    {
        const std::string written = WrittenPrefs();
        return written.contains("b DirectDraw=TRUE") ||
               (MCPrefsDefaults::FullScreen && !written.contains("b DirectDraw=FALSE"));
    }

    /// <summary>The window's change <paramref name="type"/> as SDL tells it, through the game's input.</summary>
    void WindowChanges(SDL_EventType type)
    {
        SDL_Event event{};
        event.type = type;
        MCInput::HandleEvent(event);
    }
}

/// <summary>
/// Port-only (Redux HD 0.9.1; the user, 18 Dec: "when i maximize the window on the hp, it still shows the top bar"):
/// DISPLAY's FULL SCREEN, its first row, switches the window as it's chosen, CANCEL leaving it (kept then, without the
/// screen's other changes); maximizing the window goes full screen; the window's own way in or out (the Mac's green
/// button) and Alt+Enter are followed: each kept for the next start. The tests' window stays hidden, which SDL switches
/// once it's shown.
/// </summary>
TEST_CASE_ISOLATED(
    "game: FULL SCREEN, a maximized window, the window's own switch and Alt+Enter are kept for the next start")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    // From a window (the test game's PREFS.CFG, as 1998's, has full screen on).
    const int fullScreen = GFullScreen;
    InitWindowMode();
    REQUIRE(GFullScreen == 0);
    const int scrollSpeed = GScrollSpeed;

    // The row, its line its key; switched on with the scroll speed changed, then CANCEL.
    const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
    prefs->ShowSection(MCSection::Display);
    RunFrames(SettleFrames);
    const std::span<const MCSettingsModel::MCSetting> all = MCSettingsModel::All();
    const auto first = std::ranges::find(all, MCSection::Display, &MCSettingsModel::MCSetting::Section);
    REQUIRE(first != all.end());
    CHECK_EQ(first->Id, "full-screen");
    CHECK_EQ(Find(*prefs, "line-full-screen").GetInnerRML(), "Alt+Enter switches it too.");
    Find(*prefs, "scroll-speed").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    const int changed = GScrollSpeed;
    REQUIRE(changed != scrollSpeed);
    Find(*prefs, "full-screen").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    CHECK_EQ(GFullScreen, 1);
    CHECK(!KeptFullScreen());

    // Switched from anywhere while it shows (Alt+Enter), the row follows.
    for (const int now : {0, 1})
    {
        MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_RETURN);
        RunFrames(SettleFrames);
        CHECK_EQ(GFullScreen, now);
        CHECK_EQ(MCRmlKit::Choice(Find(*prefs, "full-screen")), now);
    }

    CHECK(!KeptFullScreen());
    PressEscape();
    CheckOnMainMenu();
    CHECK_EQ(GFullScreen, 1);
    CHECK_EQ(GScrollSpeed, scrollSpeed);
    CHECK(KeptFullScreen());
    CHECK(!WrittenPrefs().contains(std::format("l ScrollSpeed={}", changed)));

    // The window's own way out: followed. Maximized: full screen. Alt+Enter: a window. The window's own way in.
    WindowChanges(SDL_EVENT_WINDOW_LEAVE_FULLSCREEN);
    CHECK_EQ(GFullScreen, 0);
    CHECK(!KeptFullScreen());
    WindowChanges(SDL_EVENT_WINDOW_MAXIMIZED);
    CHECK_EQ(GFullScreen, 1);
    CHECK(KeptFullScreen());
    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_RETURN);
    CHECK_EQ(GFullScreen, 0);
    CHECK(!KeptFullScreen());
    WindowChanges(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    CHECK_EQ(GFullScreen, 1);
    CHECK(KeptFullScreen());
    GFullScreen = fullScreen;
}

namespace
{
    /// <summary>The most a test waits for the settings' writer (a write held, then let go, or a dialog to show).</summary>
    constexpr auto MostPrefsWait = std::chrono::seconds(10);

    /// <summary>What the settings' writes seen by <see cref="MCHeldPrefsDisk"/> share with the test.</summary>
    struct MCPrefsWrites
    {
        std::mutex Lock;
        std::condition_variable Changed;
        int32_t Started = 0;
        std::thread::id Thread;
        bool Go = false;
        bool Fail = false;
    };

    /// <summary>
    /// The settings' disk (SetPrefsDisk): the game's own, but each write held until let go, then made (or failed, when
    /// the test says so), counted with the thread it ran on.
    /// </summary>
    class MCHeldPrefsDisk final : public MCUpdateDisk
    {
    public:
        explicit MCHeldPrefsDisk(std::shared_ptr<MCPrefsWrites> writes) : _Writes(std::move(writes)) {}

        MCStat Stat(const std::filesystem::path& path) override { return _Disk->Stat(path); }
        std::expected<bool, std::string> IsLink(const std::filesystem::path& path) override
        {
            return _Disk->IsLink(path);
        }

        std::expected<MCSha256::MCDigest, std::string> Hash(const std::filesystem::path& path) override
        {
            return _Disk->Hash(path);
        }

        std::expected<std::string, std::string> ReadText(const std::filesystem::path& path) override
        {
            return _Disk->ReadText(path);
        }

        std::expected<std::vector<std::string>, std::string> Files(const std::filesystem::path& folder) override
        {
            return _Disk->Files(folder);
        }

        bool MakeFolders(const std::filesystem::path& path) override { return _Disk->MakeFolders(path); }
        bool Rename(const std::filesystem::path& from, const std::filesystem::path& to) override
        {
            return _Disk->Rename(from, to);
        }

        bool Move(const std::filesystem::path& from, const std::filesystem::path& to) override
        {
            return _Disk->Move(from, to);
        }

        bool Remove(const std::filesystem::path& path) override { return _Disk->Remove(path); }
        bool RemoveIfEmpty(const std::filesystem::path& path) override { return _Disk->RemoveIfEmpty(path); }

        bool WriteFlushed(const std::filesystem::path& path, std::string_view bytes) override
        {
            std::unique_lock held(_Writes->Lock);
            _Writes->Started++;
            _Writes->Thread = std::this_thread::get_id();
            _Writes->Changed.notify_all();
            _Writes->Changed.wait(held, [this] { return _Writes->Go; });
            return !_Writes->Fail && _Disk->WriteFlushed(path, bytes);
        }

        bool FlushFile(const std::filesystem::path& path) override { return _Disk->FlushFile(path); }
        bool FlushFolder(const std::filesystem::path& path) override { return _Disk->FlushFolder(path); }
        std::expected<uint64_t, std::string> FreeBytes(const std::filesystem::path& path) override
        {
            return _Disk->FreeBytes(path);
        }

    private:
        std::shared_ptr<MCPrefsWrites> _Writes;
        std::unique_ptr<MCUpdateDisk> _Disk = MakeDisk();
    };

    /// <summary>
    /// While it lives, the settings are written to a <see cref="MCHeldPrefsDisk"/>; let go as it goes, so a test that
    /// ends early leaves no write waiting.
    /// </summary>
    class MCHeldPrefsWrites
    {
    public:
        MCHeldPrefsWrites()
        {
            SetPrefsDisk([writes = _Writes] { return std::make_unique<MCHeldPrefsDisk>(writes); });
        }

        MCHeldPrefsWrites(const MCHeldPrefsWrites&) = delete;
        MCHeldPrefsWrites& operator=(const MCHeldPrefsWrites&) = delete;

        ~MCHeldPrefsWrites()
        {
            LetGo();
            SetPrefsDisk({});
        }

        /// <summary>Waits (at most MostPrefsWait) for the first write to start; the thread it runs on.</summary>
        std::optional<std::thread::id> Started()
        {
            std::unique_lock held(_Writes->Lock);

            if (!_Writes->Changed.wait_for(held, MostPrefsWait, [this] { return _Writes->Started > 0; }))
            {
                return std::nullopt;
            }

            return _Writes->Thread;
        }

        /// <summary>The writes started so far.</summary>
        int32_t Writes()
        {
            const std::scoped_lock held(_Writes->Lock);
            return _Writes->Started;
        }

        /// <summary>The writes from now on fail, as on a full or failing disk.</summary>
        void Fail()
        {
            const std::scoped_lock held(_Writes->Lock);
            _Writes->Fail = true;
        }

        /// <summary>The writes from now on held again, until let go.</summary>
        void Hold()
        {
            const std::scoped_lock held(_Writes->Lock);
            _Writes->Go = false;
        }

        void LetGo()
        {
            {
                const std::scoped_lock held(_Writes->Lock);
                _Writes->Go = true;
            }

            _Writes->Changed.notify_all();
        }

    private:
        std::shared_ptr<MCPrefsWrites> _Writes = std::make_shared<MCPrefsWrites>();
    };

    /// <summary>PREFS' scroll speed as written (the game's own when it's left out).</summary>
    int ScrollSpeedInPrefs()
    {
        FinishPrefsWrites();
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::SettingsToWrite(PrefsFile)), 0);
        REQUIRE_EQ(prefs.SeekBlock(PrefsBlock), 0);
        return prefs.Read<int32_t>("ScrollSpeed").value_or(int32_t{AutoScrollSpeed});
    }
}

/// <summary>
/// Port-only (Redux HD, the WIP 15 review's #6): ACCEPT closes Preferences without waiting on the disk: the settings are
/// written on a thread of their own, one save at a time, a save asked while one is written replaced by the next (the
/// latest is what lands); the game's quit waits for the last (FinishPrefsWrites). One that fails says so over the
/// screen ACCEPT shows. Release 9 wrote and flushed prefs.cfg in ACCEPT's frame (a few ms; far more on a slow disk).
/// </summary>
TEST_CASE_ISOLATED("game: ACCEPT's settings are written off the game's thread, the latest save landing, and a save "
                   "that fails says so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    std::optional<MCHeldPrefsWrites> held(std::in_place);

    // ACCEPT with the scroll speed changed: the main menu again with the write held, on another thread.
    {
        const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
        prefs->ShowSection(MCSection::Display);
        RunFrames(SettleFrames);
        Find(*prefs, "scroll-speed").Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
        ClickOn(Find(*prefs, "accept"));
    }

    CheckOnMainMenu();
    const std::optional<std::thread::id> writer = held->Started();
    REQUIRE(writer.has_value());
    CHECK(*writer != std::this_thread::get_id());

    // Two more saves while it's held: the second replaces the first, which is never written; the latest lands.
    const int SecondSpeed = ScrollSpeeds[ScrollSpeeds.size() - 2];
    const int LatestSpeed = ScrollSpeeds.back();
    GScrollSpeed = SecondSpeed;
    const uint64_t second = SavePrefs();
    GScrollSpeed = LatestSpeed;
    const uint64_t latest = SavePrefs();
    CHECK(!PrefsWritten(latest).has_value());
    held->LetGo();
    FinishPrefsWrites();
    CHECK_EQ(held->Writes(), 2);
    CHECK(PrefsWritten(second) == std::optional<bool>(true));
    CHECK(PrefsWritten(latest) == std::optional<bool>(true));
    CHECK_EQ(ScrollSpeedInPrefs(), LatestSpeed);

    // A disk that takes no write: ACCEPT closes as ever, then says the settings couldn't be saved, over the main menu.
    // (Held till a dialog shows, below.)
    held->Fail();
    held->Hold();
    {
        const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
        ClickOn(Find(*prefs, "accept"));
    }

    // The main menu again, the dialog over it once ACCEPT's change has ended: after a dialog shown then is answered
    // (F8's question over a battle), which it would otherwise take the place of, its answer never run.
    RunWhileChanging();
    CHECK(StackNow() == std::vector{MCMenuScreens::Main()});
    constexpr std::string_view Asking = "A question first.";
    bool answered = false;
    MCRmlDialogs::Show({.Text = std::string(Asking), .Main = "OK", .OnMain = [&answered] { answered = true; }});
    held->LetGo();
    FinishPrefsWrites();
    RunFrames(SettleFrames);
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(Asking));
    MCRmlDialogs::Dialog()->PressMain();
    CHECK(answered);
    const auto start = std::chrono::steady_clock::now();

    while (!MCRmlDialogs::Shown() && std::chrono::steady_clock::now() - start < MostPrefsWait)
    {
        RunFrames(1);
    }

    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string(MCSettingsModel::NotSavedText));
    CHECK_EQ(ScrollSpeedInPrefs(), LatestSpeed);
    MCRmlDialogs::Dialog()->PressMain();
    RunFrames(SettleFrames);
    CHECK(!MCRmlDialogs::Shown());
    CheckOnMainMenu();
    held.reset();
}

/// <summary>
/// CONTROLS: a click on a key's box waits for a key (PRESS A KEY) and takes the next one, whatever it is; a modifier let
/// go alone binds alone; Escape stops the wait without leaving Preferences; a right-click clears a box; LAPTOP sets
/// 1998's laptop keys; CANCEL leaves the player's keys as they were.
/// </summary>
TEST_CASE_ISOLATED("game: CONTROLS' boxes take the next key, a modifier alone, and a right-click clears one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    const MCKeyBindings::MCKeyTable before = MCKeyBindings::Player();
    const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
    prefs->ShowSection(MCSection::Controls);
    RunFrames(SettleFrames);

    const auto row = std::ranges::find_if(MCKeyBindings::ControlRows(),
                                          [](const MCKeyBindings::MCControlRow& found) { return !found.IsHeading(); });
    REQUIRE(row != MCKeyBindings::ControlRows().end());
    const auto command = static_cast<size_t>(row->Command);
    const std::string boxId = std::format("key-{}", command);

    ClickOn(Find(*prefs, boxId));
    CHECK(prefs->Binding());
    MCScreenInput::RealKey(SDL_SCANCODE_K);
    CHECK(!prefs->Binding());
    CHECK_EQ(MCKeyBindings::KeyName(prefs->EditedKeys()[command]), "K");

    ClickOn(Find(*prefs, boxId));
    REQUIRE(prefs->Binding());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_LALT, true, SDL_KMOD_LALT);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_LALT, false, SDL_KMOD_NONE);
    CHECK(!prefs->Binding());
    CHECK_EQ(prefs->EditedKeys()[command], MCKeyBindings::FromKeyEvent(LeftAltScanCode, false, false, false));

    // Escape while a box waits is the wait's: Preferences stays.
    ClickOn(Find(*prefs, boxId));
    REQUIRE(prefs->Binding());
    const uint32_t kept = prefs->EditedKeys()[command];
    PressEscape();
    CHECK(!prefs->Binding());
    CHECK_EQ(prefs->EditedKeys()[command], kept);
    CHECK(MCRemadeTest::OnTop<MCPrefsScreen>() == prefs);
    CHECK(MCScreenFlow::Shown() == MCMenuScreens::Preferences());

    ClickOn(Find(*prefs, boxId), SDL_BUTTON_RIGHT);
    CHECK_EQ(prefs->EditedKeys()[command], MCKeyBindings::NoKey);

    ClickOn(Find(*prefs, "laptop"));
    CHECK(prefs->EditedKeys() == MCKeyBindings::Laptop());

    ClickOn(Find(*prefs, "cancel"));
    CheckOnMainMenu();
    CHECK(MCKeyBindings::Player() == before);
}

/// <summary>
/// HD AUDIO's ORCHESTRAL without the pack's orchestral music plays the stereo music, as ON does: the switch shows ON,
/// and the player's ORCHESTRAL stays theirs (a screen opened and cancelled, or ON picked again, leaves it) until they
/// pick another.
/// </summary>
TEST_CASE_ISOLATED("game: ORCHESTRAL without orchestral music shows as ON and stays the player's through CANCEL")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    REQUIRE(!MCHdAudio::HasOrchestral());
    const MCOptionalRef<const MCSettingsModel::MCSetting> audio = MCSettingsModel::Find("hd-audio");
    REQUIRE(audio.has_value());
    GHdAudio = HdAudioOrchestral;
    CHECK_EQ(audio->get().Get(), int{HdAudioOn});

    const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
    CHECK_EQ(GHdAudio, int{HdAudioOrchestral});
    audio->get().Set(HdAudioOn);
    CHECK_EQ(GHdAudio, int{HdAudioOrchestral});
    ClickOn(Find(*prefs, "cancel"));
    CheckOnMainMenu();
    CHECK_EQ(GHdAudio, int{HdAudioOrchestral});

    audio->get().Set(HdAudioOff);
    CHECK_EQ(GHdAudio, int{HdAudioOff});
}

/// <summary>
/// Port-only (Redux HD): VSync, chosen in Preferences, takes the window at once, CANCEL puts it back, and OK keeps it in
/// PREFS; frames without it are limited, but not those of a run the command line's -novsync started, which keeps
/// running without vsync whatever's chosen.
/// </summary>
TEST_CASE_ISOLATED("game: VSync chosen in Preferences takes effect at once, is put back by CANCEL and kept by OK")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    GVSync = GVSyncPreference = true;
    GUnlimitedFrames = false;
    const MCOptionalRef<const MCSettingsModel::MCSetting> vsync = MCSettingsModel::Find("vsync");
    REQUIRE(vsync.has_value());

    for (const std::string leaving : {"cancel", "accept"})
    {
        const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
        prefs->ShowSection(MCSection::Display);
        RunFrames(SettleFrames);
        Find(*prefs, "vsync").Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
        RunFrames(SettleFrames);
        CHECK_EQ(MCRmlKit::Choice(Find(*prefs, "vsync")), 0);
        MCScreenInput::SaveWindowShot("prefs_vsync");
        Find(*prefs, "frame-log").Focus();
        Find(*prefs, "frame-log").ScrollIntoView();
        RunFrames(SettleFrames);
        MCScreenInput::SaveWindowShot("prefs_frame_log");
        CHECK(!GVSync);
        CHECK_EQ(vsync->get().Get(), 0);
        ClickOn(Find(*prefs, leaving));
        CheckOnMainMenu();
        CHECK_EQ(GVSync, leaving == "cancel");
        CHECK_EQ(GVSyncPreference, GVSync);
    }

    FinishPrefsWrites();
    MCFitIniFile kept;
    REQUIRE_EQ(kept.Open(MCFileSystem::ToUtf8(MCTestGame::PrefsPath())), 0);
    REQUIRE_EQ(kept.SeekBlock("MechCommander"), 0);
    CHECK_EQ(kept.Read<bool>("VSync"), MCFitResult<bool>(false));

    // A run started with -novsync.
    GUnlimitedFrames = true;
    vsync->get().Set(1);
    CHECK(!GVSync);
    CHECK_EQ(vsync->get().Get(), 1);
    GUnlimitedFrames = false;
}

/// <summary>
/// Port-only (Redux HD): the VSync 0.9.6 turned off by itself for Direct3D 9 (PREFS "Direct3D9VSyncOff") is on again at the
/// next start, and its mark goes with the next save: turned off by the player then, it stays off.
/// </summary>
TEST_CASE_ISOLATED("game: VSync 0.9.6 turned off by itself is on again, and the player's off stays off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    GUnlimitedFrames = false;
    const auto open = [](MCFitIniFile& prefs)
    {
        FinishPrefsWrites();
        REQUIRE_EQ(prefs.Open(MCFileSystem::ToUtf8(MCTestGame::PrefsPath())), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
    };

    // As a start reads them.
    const auto start = [&open]
    {
        MCFitIniFile prefs;
        open(prefs);
        ReadPreferences(prefs);
    };

    FinishPrefsWrites();
    std::ofstream(MCTestGame::PrefsPath(), std::ios::binary | std::ios::trunc)
        << "FITini\r\n[MechCommander]\r\nst Renderer=\"software\"\r\nb VSync=FALSE\r\n"
           "b Direct3D9VSyncOff=TRUE\r\nFITend\r\n";

    // Until the settings are saved, each start.
    for (int starts = 0; starts < 2; ++starts)
    {
        start();
        CHECK(GVSync);
        CHECK(GVSyncPreference);
    }

    const std::shared_ptr<MCPrefsScreen> prefs = OpenPreferences();
    prefs->ShowSection(MCSection::Display);
    RunFrames(SettleFrames);
    Find(*prefs, "vsync").Focus();
    CHECK_EQ(MCRmlKit::Choice(Find(*prefs, "vsync")), 1);
    MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
    RunFrames(SettleFrames);
    ClickOn(Find(*prefs, "accept"));
    CheckOnMainMenu();
    CHECK(!GVSync);

    MCFitIniFile kept;
    open(kept);
    CHECK_EQ(kept.Read<bool>("VSync"), MCFitResult<bool>(false));
    CHECK(!kept.Read<bool>("Direct3D9VSyncOff").has_value());

    start();
    CHECK(!GVSync);
    CHECK(!GVSyncPreference);
}

/// <summary>
/// Escape in a single player mission opens the pause over the battlefield (its interface size; nothing spilling, every
/// text readable at the recorded windows), the mission waiting behind it; Escape and RESUME go back to the battle. ALL
/// PREFERENCES opens Preferences over the battlefield with the rows a mission can't take held, saying why, and Escape
/// comes back to the pause. ABORT MISSION asks first (CANCEL keeps the pause), then ends the mission as 1998's Enter
/// while paused did: its results a loss, then the same mission's briefing, the main menu under it.
/// </summary>
TEST_CASE_ISOLATED("game: Escape in a mission opens the pause; RESUME, ALL PREFERENCES and ABORT MISSION")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();

    PressEscape();
    REQUIRE(MCPauseScreen::Shows());
    std::shared_ptr<MCPauseScreen> pause = ThePause();
    REQUIRE(pause != nullptr);
    CHECK(GamePaused);
    CHECK_EQ(Find(*pause, "name").GetInnerRML(), "Paused");
    CHECK_EQ(Find(*pause, "leave").GetInnerRML(), "Abort mission");
    CHECK(!StepWords(Find(*pause, "scroll-speed")).empty());

    // SCREEN BRIGHTNESS between a stepper's arrows, clicked: a level each way, the first dim at the lowest, the last at
    // the highest (WIP 5's slider had none).
    Rml::Element& brightness = Find(*pause, "brightness");
    REQUIRE(brightness.GetParentNode() != nullptr);
    Rml::ElementList arrows;
    brightness.GetParentNode()->GetElementsByClassName(arrows, "arrow");
    REQUIRE_EQ(arrows.size(), size_t{2});
    const auto level = [&brightness] { return brightness.GetAttribute<int>("value", -1); };
    const int least = brightness.GetAttribute<int>("min", -1);
    const int most = brightness.GetAttribute<int>("max", -1);
    REQUIRE(least < most);
    const int startLevel = level();

    for (int click = least; click < most && level() > least; ++click)
    {
        ClickOn(*arrows.front());
    }

    CHECK(arrows.front()->IsClassSet(OffClass));
    CHECK(!arrows.back()->IsClassSet(OffClass));
    Rml::Element& number = Find(*pause, "level-brightness");
    const std::string lowest = number.GetInnerRML();
    ClickOn(*arrows.back());
    CHECK_EQ(level(), least + 1);
    CHECK_EQ(GuiSystem().GammaLevel, least + 1);
    CHECK(number.GetInnerRML() != lowest);
    CHECK(!arrows.front()->IsClassSet(OffClass));

    for (int click = least; click < most && level() < most; ++click)
    {
        ClickOn(*arrows.back());
    }

    CHECK(arrows.back()->IsClassSet(OffClass));
    ClickOn(*arrows.back());
    CHECK_EQ(level(), most);
    ClickOn(*arrows.front());
    CHECK_EQ(level(), most - 1);

    for (int click = least; click < most && level() != startLevel; ++click)
    {
        ClickOn(*(level() > startLevel ? arrows.front() : arrows.back()));
    }

    CHECK_EQ(level(), startLevel);

    const int32_t turn = Turn;
    RunFrames(SettleFrames);
    CHECK_EQ(Turn, turn);

    for (const MCWindowSize& window : FrameWindows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));
        RunFrames(SettleFrames);
        CHECK_EQ(std::format("{}x{}: {}", window.Width, window.Height, Problems(Menus().Mission())),
                 std::format("{}x{}: ", window.Width, window.Height));
        MCScreenInput::SaveWindowShot(std::format("pause_{}x{}", window.Width, window.Height));
    }

    PressEscape();
    CHECK(!MCPauseScreen::Shows());
    CHECK(!GamePaused);
    RunFrames(SettleFrames);
    CHECK(Turn > turn);

    PressEscape();
    pause = ThePause();
    REQUIRE(pause != nullptr);
    ClickOn(Find(*pause, "resume"));
    CHECK(!MCPauseScreen::Shows());
    CHECK(!GamePaused);

    // ALL PREFERENCES: over the battlefield, the pause hidden, the held rows saying why.
    PressEscape();
    pause = ThePause();
    REQUIRE(pause != nullptr);
    ClickOn(Find(*pause, "all"));
    const std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OnTop<MCPrefsScreen>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(prefs != nullptr);
    CHECK(prefs->Place() == MCPrefsScreen::MCPlace::Mission);
    CHECK(!pause->Shown());
    CHECK(GamePaused);

    prefs->ShowSection(MCSection::Display);
    RunFrames(SettleFrames);
    CHECK(Find(*prefs, "row-renderer").IsClassSet(HeldClass));
    CHECK_EQ(Find(*prefs, "line-renderer").GetInnerRML(), NotInMission);
    prefs->ShowSection(MCSection::Game);
    RunFrames(SettleFrames);
    CHECK(Find(*prefs, "row-difficulty").IsClassSet(HeldClass));
    CHECK_EQ(Find(*prefs, "line-difficulty").GetInnerRML(), BetweenMissions);

    for (const MCWindowSize& window : FrameWindows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));

        for (const MCSection section : {MCSection::Game, MCSection::Display})
        {
            prefs->ShowSection(section);
            RunFrames(SettleFrames);
            const std::string where =
                std::format("{}x{}, {}: ", window.Width, window.Height, MCSettingsModel::SectionName(section));
            CHECK_EQ(where + Problems(Menus().Mission()), where);
            MCScreenInput::SaveWindowShot(std::format(
                "prefs_mission_{}_{}x{}", Lower(MCSettingsModel::SectionName(section)), window.Width, window.Height));
        }
    }

    PressEscape();
    CHECK(MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission) == pause);
    CHECK(pause->Shown());
    CHECK(GamePaused);

    // ABORT MISSION asks first; Escape keeps the pause and the mission.
    ClickOn(Find(*pause, "leave"));
    std::shared_ptr<MCQuestionWindow> question = AbortQuestion();
    REQUIRE(question != nullptr);
    PressEscape();
    CHECK(AbortQuestion() == nullptr);
    CHECK(MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission) == pause);
    CHECK(GamePaused);
    CHECK_EQ(Mission()->EndScenarioRequested, 0);

    // Answered: the results as a loss, then the mission's briefing again (REPLAY), the main menu under it.
    ClickOn(Find(*pause, "leave"));
    question = AbortQuestion();
    REQUIRE(question != nullptr);
    ClickOn(Find(*question, "yes"));
    CHECK(!MCPauseScreen::Shows());
    CHECK(!GamePaused);

    for (int32_t frame = 0; frame < MostFrames && Mission()->State != MCMissionState::Results; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    REQUIRE(Mission()->State == MCMissionState::Results);
    CHECK(ScenarioResult <= MostLostResult);
    RunWhileChanging();
    Mission()->LeaveResults();
    RunWhileChanging();
    REQUIRE(GlobalLog() != nullptr);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    const std::vector<MCScreenId> landed = {MCMenuScreens::Main(), MCMenuScreens::Campaign()};
    CHECK(StackNow() == landed);
    CHECK_EQ(MCScreenFlow::Unrouted(), 0u);
    CHECK(!Menus().Mission().Showing());
}

/// <summary>
/// The Pause key's box over the battlefield (1998's: "Press ENTER to abort mission, ESC to resume mission"): Escape
/// resumes at once, as it says, no menu in between; Enter asks as the pause's ABORT MISSION does, CANCEL going back to the
/// box, and ends the mission only once answered.
/// </summary>
TEST_CASE_ISOLATED("game: the Pause key's box: Escape resumes, and Enter asks before the mission is aborted")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();

    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    REQUIRE(GamePaused);
    PressEscape();
    CHECK(!GamePaused);
    CHECK(!MCPauseScreen::Shows());

    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    REQUIRE(GamePaused);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(AbortQuestion() != nullptr);
    CHECK(GamePaused);
    CHECK_EQ(Mission()->EndScenarioRequested, 0);
    MCScreenInput::SaveWindowShot("pause_key_abort");

    // CANCEL: the box again, the battle still paused; Escape resumes it.
    PressEscape();
    CHECK(AbortQuestion() == nullptr);
    CHECK(GamePaused);
    CHECK(!MCPauseScreen::Shows());
    CHECK_EQ(Mission()->EndScenarioRequested, 0);
    MCScreenInput::SaveWindowShot("pause_key_box");
    PressEscape();
    CHECK(!GamePaused);

    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(AbortQuestion() != nullptr);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    CHECK(AbortQuestion() == nullptr);
    CHECK_EQ(Mission()->EndScenarioRequested, -1);
    CHECK(!GamePaused);
}

/// <summary>
/// The Pause key's box takes its Enter and Escape for itself: what the player bound to Enter (QUICK LOAD, STOP) isn't
/// done under its question, which left the battle for an earlier quick save, or gave the order, unanswered. Held,
/// Escape resumes once, by its first press: its repeats don't open the pause menu.
/// </summary>
TEST_CASE_ISOLATED("game: the Pause key's box takes Enter and Escape for itself, and a held Escape resumes once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t EnterKey = 0x1c;
    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface();
    REQUIRE(tactical != nullptr);
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());

    for (const MCKeyCommand bound : {MCKeyCommand::Stop, MCKeyCommand::QuickLoad})
    {
        MCTest::Scope scope(bound == MCKeyCommand::Stop ? "STOP" : "QUICK LOAD");
        uint32_t& key = tactical->Keys[static_cast<size_t>(bound)];
        const uint32_t was = std::exchange(key, EnterKey);
        MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
        REQUIRE(GamePaused);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_RETURN, true, SDL_KMOD_NONE);
        CHECK(!MCScreenChange::Running());
        CHECK(tactical->CurrentMode() != MCInterfaceMode::Stop);
        MCScreenInput::RealKeyEvent(SDL_SCANCODE_RETURN, false, SDL_KMOD_NONE);
        REQUIRE(AbortQuestion() != nullptr);
        CHECK_EQ(Mission()->EndScenarioRequested, 0);
        PressEscape();
        CHECK(AbortQuestion() == nullptr);
        PressEscape();
        CHECK(!GamePaused);
        key = was;
    }

    // Escape held: the battle goes on, and the pause menu opens at the next press.
    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    REQUIRE(GamePaused);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_ESCAPE, true, SDL_KMOD_NONE);
    CHECK(!GamePaused);

    for (int repeat = 0; repeat < HeldKeyRepeats; repeat++)
    {
        MCScreenInput::SendKeyEvent(SDL_SCANCODE_ESCAPE, true, SDL_KMOD_NONE, true);
        RunFrames(1);
    }

    CHECK(!GamePaused);
    CHECK(!MCPauseScreen::Shows());
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_ESCAPE, false, SDL_KMOD_NONE);
    PressEscape();
    CHECK(MCPauseScreen::Shows());
}

/// <summary>
/// The Pause key's box has its Enter and Escape before a support being aimed, which holds the mouse and took every key:
/// Enter bound to QUICK LOAD loaded an earlier battle unasked. What's aimed is as the player left it once the box is
/// answered: a support armed by its key held is let go as the question takes the keys (its key's release with them), one
/// armed by a click waits for its target, and neither the question nor the resumed battle calls it.
/// </summary>
TEST_CASE_ISOLATED("game: the Pause key's box has Enter and Escape before a support being aimed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t EnterKey = 0x1c;
    constexpr size_t SensorButton = 2;
    constexpr int32_t Sensor = MCBattleModel::SupportCommands[SensorButton];
    constexpr int32_t Strikes = 2;
    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface();
    REQUIRE(tactical != nullptr);
    const MCBattleModel& battle = tactical->Battle();
    HomeCommander()->SetNumSensorStrikes(Strikes);
    RunFrames(1);
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());
    tactical->Keys[static_cast<size_t>(MCKeyCommand::QuickLoad)] = EnterKey;

    // The Pause key, then the sensor strike's key held: Enter asks, and nothing is loaded.
    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    REQUIRE(GamePaused);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_3, true, SDL_KMOD_NONE);
    REQUIRE(battle.IsArmed(Sensor));
    REQUIRE(tactical->HoldsSupport(Sensor));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    CHECK(!MCScreenChange::Running());
    REQUIRE(AbortQuestion() != nullptr);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_3, false, SDL_KMOD_NONE);
    PressEscape();
    CHECK(AbortQuestion() == nullptr);
    CHECK(GamePaused);
    CHECK(!battle.IsArmed(Sensor));
    CHECK(!tactical->HoldsSupport(Sensor));

    // Armed again by its key, as before; Escape resumes, and its key let go lets it go.
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_3, true, SDL_KMOD_NONE);
    REQUIRE(battle.IsArmed(Sensor));
    PressEscape();
    CHECK(!GamePaused);
    CHECK(battle.IsArmed(Sensor));
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_3, false, SDL_KMOD_NONE);
    CHECK(!battle.IsArmed(Sensor));

    // Armed by a click, its target's click held as Enter asks: it waits under the question, CANCEL (Escape) and the
    // battle's Escape, the player's strikes as they were; the click let go calls it.
    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    REQUIRE(GamePaused);
    tactical->ClickSupport(SensorButton);
    REQUIRE(battle.IsArmed(Sensor));
    const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
    REQUIRE(pane != nullptr);
    MCScreenInput::RealMove(pane->GlobalX() + (pane->Width() / 2), pane->GlobalY() + (pane->Height() / 2));
    MCScreenInput::RealButton(true);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(AbortQuestion() != nullptr);
    RunFrames(SettleFrames);
    CHECK(battle.IsArmed(Sensor));
    PressEscape();
    CHECK(AbortQuestion() == nullptr);
    CHECK(GamePaused);
    CHECK(battle.IsArmed(Sensor));
    PressEscape();
    CHECK(!GamePaused);
    CHECK(!MCPauseScreen::Shows());
    CHECK(battle.IsArmed(Sensor));
    CHECK(tactical->HoldsSupport(Sensor));
    CHECK_EQ(HomeCommander()->NumSensorStrikes, Strikes);
    MCScreenInput::RealButton(false);
    CHECK(!battle.IsArmed(Sensor));

    // Escape in the battle lets an armed one go, as ever.
    tactical->ClickSupport(SensorButton);
    REQUIRE(battle.IsArmed(Sensor));
    PressEscape();
    CHECK(!battle.IsArmed(Sensor));
    CHECK(!GamePaused);

    // With nothing aimed, a button held on the battlefield as Enter asks (units boxed) is let go: come up under the
    // question, the battle would have it held until the next click.
    MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
    REQUIRE(GamePaused);
    MCScreenInput::RealButton(true);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(AbortQuestion() != nullptr);
    RunFrames(SettleFrames);
    MCScreenInput::RealButton(false);
    PressEscape();
    CHECK(AbortQuestion() == nullptr);
    CHECK(MCInput::GetAsyncKeyState(VK_LBUTTON) >= 0);
    CHECK(GuiSystem().GrabbedObject() == nullptr);
    PressEscape();
    CHECK(!GamePaused);
}

/// <summary>
/// A key changed in CONTROLS over the battlefield (Escape, ALL PREFERENCES, CONTROLS, ACCEPT) works as the battle
/// resumes: the battle's own copy of the keys, taken as the mission starts, is taken again as Preferences keeps them.
/// </summary>
TEST_CASE_ISOLATED("game: a key changed from the pause works as the battle resumes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    PressEscape();
    const std::shared_ptr<MCPauseScreen> pause = ThePause();
    REQUIRE(pause != nullptr);
    ClickOn(Find(*pause, "all"));
    const std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OnTop<MCPrefsScreen>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(prefs != nullptr);
    prefs->ShowSection(MCSection::Controls);
    RunFrames(SettleFrames);

    const auto row = std::ranges::find_if(MCKeyBindings::ControlRows(),
                                          [](const MCKeyBindings::MCControlRow& found) { return !found.IsHeading(); });
    REQUIRE(row != MCKeyBindings::ControlRows().end());
    const auto command = static_cast<size_t>(row->Command);
    ClickOn(Find(*prefs, std::format("key-{}", command)));
    REQUIRE(prefs->Binding());
    MCScreenInput::RealKey(SDL_SCANCODE_K);
    const uint32_t changed = prefs->EditedKeys()[command];
    CHECK_EQ(MCKeyBindings::KeyName(changed), "K");
    const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface();
    REQUIRE(tactical != nullptr);
    REQUIRE(tactical->Key(row->Command) != changed);

    ClickOn(Find(*prefs, "accept"));
    RunFrames(SettleFrames);
    REQUIRE(ThePause() == pause);
    ClickOn(Find(*pause, "resume"));
    CHECK(!MCPauseScreen::Shows());
    CHECK(!GamePaused);
    CHECK_EQ(tactical->Key(row->Command), changed);
}

/// <summary>
/// DISPLAY's RANGE RINGS changed over the battlefield with TOGGLE's rings on: tried and cancelled, they're there as the
/// battle resumes (red before: the frames drawn while it was tried put them away); accepted, they're gone, and TOGGLE
/// accepted after it starts with them off.
/// </summary>
TEST_CASE_ISOLATED(
    "game: range rings toggled on come back with Preferences' CANCEL, and go with another setting accepted")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    GRangeRings = RangeRingsToggle;
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    REQUIRE(MCRangeRings::Shown());

    // The setting one step along (TOGGLE to HOLD by Left, back by Right), a few frames looked at, and the button pressed.
    const auto change = [](SDL_Scancode step, const std::string& button)
    {
        PressEscape();
        const std::shared_ptr<MCPauseScreen> pause = ThePause();
        REQUIRE(pause != nullptr);
        ClickOn(Find(*pause, "all"));
        const std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OnTop<MCPrefsScreen>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(prefs != nullptr);
        prefs->ShowSection(MCSection::Display);
        RunFrames(SettleFrames);
        const int before = GRangeRings;
        Find(*prefs, "range-rings").Focus();
        MCScreenInput::RealKey(step);
        RunFrames(SettleFrames);
        CHECK(GRangeRings != before);
        ClickOn(Find(*prefs, button));
        RunFrames(SettleFrames);
        REQUIRE(ThePause() == pause);
        ClickOn(Find(*pause, "resume"));
        RunFrames(SettleFrames);
        CHECK(!GamePaused);
    };

    change(SDL_SCANCODE_LEFT, "cancel");
    CHECK_EQ(GRangeRings, static_cast<int>(RangeRingsToggle));
    CHECK(MCRangeRings::Shown());

    change(SDL_SCANCODE_LEFT, "accept");
    CHECK_EQ(GRangeRings, static_cast<int>(RangeRingsHold));
    CHECK(!MCRangeRings::Shown());

    change(SDL_SCANCODE_RIGHT, "accept");
    CHECK_EQ(GRangeRings, static_cast<int>(RangeRingsToggle));
    CHECK(!MCRangeRings::Shown());
}

/// <summary>
/// A match's pause (MCPauseScreen for multiplayer, made as Escape in a match makes it): MENU, the battle playing on
/// behind it; LEAVE MATCH asks "Exit multiplayer?" first, CANCEL (Escape) keeps the pause, EXIT leaves the match as
/// 1998's box did (the mission ends with the leaver's result).
/// </summary>
TEST_CASE_ISOLATED("game: a match's pause: the battle goes on, and LEAVE MATCH asks first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    const MCGuiHandle<MCPauseScreen> pause = MCRmlFlow::Menus().Mission().CreateChild<MCPauseScreen>(
        [](MCPauseScreen& made) { made.Back = [&made] { made.Resume(); }; }, true);
    REQUIRE(pause->Open().has_value());
    const std::shared_ptr<MCPauseScreen> shown = pause.Lock();
    REQUIRE(shown != nullptr);
    RunFrames(SettleFrames);
    CHECK_EQ(Find(*shown, "name").GetInnerRML(), "Menu");
    CHECK_EQ(Find(*shown, "leave").GetInnerRML(), "Leave match");
    CHECK(!GamePaused);
    const int32_t turn = Turn;
    RunFrames(SettleFrames);
    CHECK(Turn > turn);

    for (const MCWindowSize& window : FrameWindows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));
        RunFrames(SettleFrames);
        CHECK_EQ(std::format("{}x{}: {}", window.Width, window.Height, Problems(Menus().Mission())),
                 std::format("{}x{}: ", window.Width, window.Height));
        MCScreenInput::SaveWindowShot(std::format("pause_mp_{}x{}", window.Width, window.Height));
    }

    ClickOn(Find(*shown, "leave"));
    std::shared_ptr<MCQuestionWindow> question = MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(question != nullptr);
    CHECK_EQ(Find(*question, "heading").GetInnerRML(), "Exit multiplayer?");
    CHECK_EQ(Find(*question, "yes").GetInnerRML(), "Exit");
    CHECK(Find(*question, "eyebrow").IsClassSet(HiddenClass));
    PressEscape();
    CHECK(MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission) == shown);
    CHECK_EQ(Mission()->EndScenarioRequested, 0);

    ClickOn(Find(*shown, "leave"));
    question = MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(question != nullptr);
    // Enter answers.
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunFrames(SettleFrames);
    // The pause and its question gone (the match's remade results may come up on the layer as it ends).
    CHECK(!shown->Shown());
    CHECK(MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission) == nullptr);
    CHECK_EQ(Mission()->EndScenarioRequested, -1);
    CHECK_EQ(ScenarioResult, LeftMatchResult);
}

namespace
{
    /// <summary>
    /// What shows of the mouse at a spot, in words: the pointer's shape, what of the battle it's on, and whether that
    /// one's name shows.
    /// </summary>
    std::string MouseWords(int32_t shape, MCMouseTarget target, bool tag)
    {
        return std::format("shape {}, over {}{}", shape, std::to_underlying(target), tag ? ", named" : "");
    }

    std::string MouseShown()
    {
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        return MouseWords(MCCursorShapeShown(), iface->MouseTarget, iface->FloatingTags[0]->IsShowing());
    }

    /// <summary>What of the battle the mouse is on; none over its ground.</summary>
    std::shared_ptr<MCGameObject> UnderMouse()
    {
        return std::static_pointer_cast<MCGameObject>(LockObject(TacticalInterface()->MouseObject));
    }

    /// <summary>One of the mission's buildings, standing.</summary>
    MCGameObject& ABuilding()
    {
        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                if (object != nullptr && object->ObjectClass == MCObjectClass::Building)
                {
                    return static_cast<MCGameObject&>(*object);
                }
            }
        }

        FAIL("the mission has no building");
    }

    /// <summary>
    /// A spot of the battle under the mouse at which <paramref name="found"/> says so, looked for over the whole view
    /// but its scrolling edges; the mouse is put there as play puts it.
    /// </summary>
    MCPoint MoveToSpot(const std::function<bool()>& found)
    {
        constexpr int32_t Edge = 16;
        constexpr int32_t Step = 6;
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();

        for (int32_t y = Edge; y < pane->Height() - Edge; y += Step)
        {
            for (int32_t x = Edge; x < pane->Width() - Edge; x += Step)
            {
                MCGuiEvent event;
                event.Clear();
                event.Type = MCGuiEventType::MouseMove;
                event.X = pane->GlobalX() + x;
                event.Y = pane->GlobalY() + y;
                event.Target = ScreenWindow()->FindObject(event.X, event.Y);

                if (event.TargetObject() != pane)
                {
                    continue;
                }

                iface->UpdateMouseState(event);

                if (found())
                {
                    MCScreenInput::RealMove(event.X, event.Y);
                    return {event.X, event.Y};
                }
            }
        }

        FAIL("no such spot in the view");
        return {};
    }
}

/// <summary>
/// With a menu or a question over a battle, playing on under it or waiting, the mouse is the menu's: the pointer is the
/// menus' arrow wherever it goes, and the battle under it is over nothing (no name, no health bar, no order's pointer) and
/// doesn't scroll at its edges. As the menu closes the battle's pointer is back at once, where the mouse stands. Red
/// before: the pointer over MENU was the battle's (move, attack, can't go there), and units under it lit up.
/// </summary>
TEST_CASE_ISOLATED("game: with a menu over the battle the pointer is the menus', and nothing under it answers")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();

    for (const std::shared_ptr<MCForceUnit>& unit : iface->Battle().Force)
    {
        iface->SelectMech(unit->PartId);
    }

    REQUIRE(iface->AnySelected(true));
    const std::string overMenu =
        MouseWords(std::to_underlying(MCInterfaceCursor::Normal), MCMouseTarget::Nothing, false);
    // The ground, with an order's pointer over it, and a unit, with its name.
    const MCPoint ground = MoveToSpot(
        [] { return GuiSystem().CursorShape != std::to_underlying(MCInterfaceCursor::Normal) && !UnderMouse(); });
    const std::string overGround = MouseShown();
    const MCPoint unit = MoveToSpot([&] { return iface->MouseTarget == MCMouseTarget::OwnMover; });
    const std::string overUnit = MouseShown();
    CHECK_EQ(overUnit, MouseWords(std::to_underlying(MCInterfaceCursor::Normal), MCMouseTarget::OwnMover, true));

    // A menu over the battle: how it opens, and how it's let go.
    struct MCMenuOver
    {
        const char* Name;
        std::function<void()> Open;
        std::function<void()> Close;
    };

    MCGuiHandle<MCPauseScreen> match;
    const auto matchMenu = [&match]
    {
        match = MCRmlFlow::Menus().Mission().CreateChild<MCPauseScreen>(
            [](MCPauseScreen& made) { made.Back = [&made] { made.Resume(); }; }, true);
        REQUIRE(match->Open().has_value());
        RunFrames(SettleFrames);
        CHECK(!GamePaused);
    };

    const std::array<MCMenuOver, 5> menus = {{
        {"a match's MENU", matchMenu, [] { PressEscape(); }},
        {"a match's LEAVE MATCH",
         [&]
         {
             matchMenu();
             ClickOn(Find(*match, "leave"));
             REQUIRE(MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission) != nullptr);
         },
         []
         {
             PressEscape();
             PressEscape();
         }},
        {"a match's ALL PREFERENCES",
         [&]
         {
             matchMenu();
             ClickOn(Find(*match, "all"));
             REQUIRE(MCRemadeTest::OnTop<MCPrefsScreen>(MCRemadeTest::MCLayer::Mission) != nullptr);
         },
         []
         {
             PressEscape();
             PressEscape();
         }},
        {"single player's pause",
         []
         {
             PressEscape();
             REQUIRE(MCPauseScreen::Shows());
         },
         [] { PressEscape(); }},
        {"a notice",
         []
         {
             MCRmlDialogs::Show({.Text = "A notice."}, MCRmlFlow::MCOn::Mission);
             RunFrames(SettleFrames);
             REQUIRE(MCRmlDialogs::Shown());
         },
         [] { MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->PressMain(); }},
    }};

    for (const MCMenuOver& menu : menus)
    {
        for (const auto& [spot, over] : {std::pair{ground, overGround}, std::pair{unit, overUnit}})
        {
            MCTest::Scope scope(std::format("{}, from {}", menu.Name, over));
            MCScreenInput::RealMove(spot.x, spot.y);
            REQUIRE_EQ(MouseShown(), over);
            menu.Open();
            // Moved to the view's edge, which doesn't scroll, and back: nothing of the battle's.
            CHECK_EQ(MouseShown(), overMenu);
            const MCVector3D eye = Eye()->Position;
            MCScreenInput::RealMove(0, spot.y);
            RunFrames(SettleFrames);
            CHECK_EQ(MouseShown(), overMenu);
            CHECK_EQ(Eye()->Position.X, eye.X);
            CHECK_EQ(Eye()->Position.Y, eye.Y);
            MCScreenInput::RealMove(spot.x, spot.y);
            CHECK_EQ(MouseShown(), overMenu);
            // Closed, the mouse left where it is: the battle's pointer again in the next frame.
            menu.Close();
            RunFrames(1);
            REQUIRE(!Menus().Mission().Showing());
            CHECK_EQ(MouseShown(), over);
        }
    }

    // A building the mouse is on has its health bar while it is (MCGameObject::Selected), and none under a menu.
    Scenario()->GodMode = 1;
    Eye()->ChangeTarget(nullptr, false);
    Eye()->SetPosition(ABuilding().GetPosition());
    RunFrames(SettleFrames);
    MoveToSpot([&] { return UnderMouse() != nullptr && UnderMouse()->ObjectClass == MCObjectClass::Building; });
    const std::shared_ptr<MCGameObject> building = UnderMouse();
    REQUIRE(building != nullptr);
    CHECK(building->Selected != 0);
    matchMenu();
    CHECK_EQ(MouseShown(), overMenu);
    CHECK(building->Selected == 0);
    PressEscape();
    RunFrames(1);
    CHECK(building->Selected != 0);
}

/// <summary>
/// What the player had pressed in the battle as MENU, a question or another program takes the mouse is given up: the
/// ground under a held button takes no order, a box being drawn selects no one, and a support aimed isn't called but
/// waits on for its target. The next click is a click like any other, and so is one made whole before the menu came. In
/// single player and in a match. Red before: the battle took the button as let go there, under the menu.
/// </summary>
TEST_CASE_ISOLATED("game: a press held in the battle as a menu, a question or another program comes up does nothing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr size_t SensorButton = 2;
    constexpr int32_t Sensor = MCBattleModel::SupportCommands[SensorButton];
    constexpr int32_t Strikes = 2;
    constexpr int32_t OrderFrames = 5;
    constexpr std::string_view Port = "29585";
    const MCTestGame::KeepPrefs keptPrefs;
    StartBattle();
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    const MCBattleModel& battle = iface->Battle();
    const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
    const auto selectAll = [&iface]
    {
        for (const std::shared_ptr<MCForceUnit>& unit : iface->Battle().Force)
        {
            iface->SelectMech(unit->PartId);
            iface->CommandParser->AddSubject(unit->PartId);
        }
    };

    // An order given, taken up by its pilot yet or not.
    const auto ordered = [&battle]
    {
        return std::ranges::any_of(battle.Force,
                                   [](const std::shared_ptr<MCForceUnit>& unit)
                                   {
                                       const std::shared_ptr<MCMechWarrior> pilot =
                                           GetMoverFromPartId(unit->PartId)->GetPilot();
                                       return pilot->CurTacOrder.Code != MCTacticalOrderCode::None ||
                                              pilot->GetTacOrderQueueSize() > 0 ||
                                              pilot->NewTacOrderReceivedOf(MCOrderState::Player) != 0;
                                   });
    };

    const auto stop = [&battle]
    {
        for (const std::shared_ptr<MCForceUnit>& unit : battle.Force)
        {
            const std::shared_ptr<MCMechWarrior> pilot = GetMoverFromPartId(unit->PartId)->GetPilot();
            pilot->ClearTacOrderQueue();
            pilot->ClearCurTacOrder(1, 0);
            pilot->NewTacOrderReceivedOf(MCOrderState::Player) = 0;
        }
    };

    // Open ground the units may be sent to.
    const auto movable = []
    {
        return GuiSystem().CurrentCursor == static_cast<MCCursorType>(MCInterfaceCursor::Move) &&
               UnderMouse() == nullptr;
    };

    // Nothing of the press is left: no button held, nothing with the mouse, the pointer shown.
    const auto letGo = [&iface]
    {
        return !iface->MouseDown && iface->DragTarget.expired() && GuiSystem().GrabbedObject() == nullptr &&
               !GuiSystem().CursorHidden && MCInput::GetAsyncKeyState(VK_LBUTTON) >= 0;
    };

    // What takes the mouse from the battle, and gives it back; what the player does first, before the press.
    struct MCOver
    {
        const char* Name;
        std::function<void()> First;
        std::function<void()> Open;
        std::function<void()> Close;
    };

    const MCOver menu{"MENU", [] {},
                      []
                      {
                          PressEscape();
                          REQUIRE(MCPauseScreen::Shows());
                          RunFrames(SettleFrames);
                      },
                      []
                      {
                          PressEscape();
                          RunFrames(SettleFrames);
                          REQUIRE(!MCPauseScreen::Shows());
                      }};
    const MCOver question{"the Pause key's question",
                          []
                          {
                              MCScreenInput::RealKey(SDL_SCANCODE_PAUSE);
                              REQUIRE(GamePaused);
                          },
                          []
                          {
                              MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
                              REQUIRE(AbortQuestion() != nullptr);
                              RunFrames(SettleFrames);
                          },
                          []
                          {
                              PressEscape();
                              PressEscape();
                              RunFrames(SettleFrames);
                              REQUIRE(!GamePaused);
                          }};
    const auto front = [](uint32_t type)
    {
        SDL_Event event{};
        event.type = type;
        event.window.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        MCInput::HandleEvent(event);
        RunFrames(SettleFrames);
    };

    const MCOver away{"another program", [] {}, [&front] { front(SDL_EVENT_WINDOW_FOCUS_LOST); },
                      [&front] { front(SDL_EVENT_WINDOW_FOCUS_GAINED); }};

    const auto drops = [&](const MCOver& over)
    {
        MCTest::Scope scope(over.Name);
        const auto held = [&over]
        {
            over.Open();
            MCScreenInput::RealButton(false);
            over.Close();
        };

        // The ground, units selected: sent nowhere.
        iface->ClearMechSelection();
        selectAll();
        REQUIRE(iface->AnySelected(true));
        const MCPoint ground = MoveToSpot(movable);
        stop();
        REQUIRE(!ordered());
        over.First();
        MCScreenInput::RealButton(true);
        REQUIRE(iface->MouseDown);
        held();
        RunFrames(OrderFrames);
        CHECK(!ordered());
        CHECK(iface->AnySelected(true));
        CHECK(letGo());

        // Escape opens no MENU while a box or a support has the mouse.
        if (&over == &menu)
        {
            return;
        }

        // A box drawn over them: no one selected.
        over.First();
        iface->ClearMechSelection();
        MCScreenInput::RealMove(ground.x, ground.y);
        MCScreenInput::RealButton(true);
        MCScreenInput::RealMove(pane->GlobalX() + pane->Width() * 3 / 4, pane->GlobalY() + pane->Height() * 3 / 4);
        const std::shared_ptr<MCViewWindow> dragged = iface->DragTarget.lock();
        REQUIRE(dragged != nullptr);
        held();
        CHECK(!iface->AnySelected(true));
        CHECK(letGo());
        CHECK((dragged->SelectionBox == std::array<float, 4>{}));

        // (A support aimed under the question has its click again with the battle: "the Pause key's box has Enter and
        // Escape before a support being aimed".)
        if (&over == &question)
        {
            return;
        }

        // A support aimed, its target's click held as the mouse goes (seen by the game a frame before, or not yet: one
        // slow frame saw both): not called, and still with the pointer.
        MCScreenInput::RealMove(ground.x, ground.y);
        HomeCommander()->SetNumSensorStrikes(Strikes);
        RunFrames(1);
        iface->ClickSupport(SensorButton);
        REQUIRE(battle.IsArmed(Sensor));

        for (const bool seen : {true, false})
        {
            MCTest::Scope click(seen ? "its click seen" : "its click not seen yet");
            MCScreenInput::SendButton(true);
            RunFrames(seen ? 1 : 0);
            held();
            RunFrames(OrderFrames);
            CHECK_EQ(HomeCommander()->NumSensorStrikes, Strikes);
            CHECK(battle.IsArmed(Sensor));
            CHECK(iface->HoldsSupport(Sensor));
        }

        // The next click calls it, once.
        MCScreenInput::RealClick(ground.x, ground.y);
        RunFrames(OrderFrames);
        CHECK(!battle.IsArmed(Sensor));
        CHECK_EQ(HomeCommander()->NumSensorStrikes, Strikes - 1);
        CHECK(letGo());
    };

    // What takes a press without holding the mouse: a support's button hears no click it never had, and the minimap is
    // dragged no more.
    const auto dropsUnheld = [&](const MCOver& over)
    {
        MCTest::Scope scope(over.Name);
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        const auto pressOn = [&over](MCGuiObject& object, uint8_t button, const std::function<bool()>& taken)
        {
            float scaleX = 1.0f;
            float scaleY = 1.0f;
            MCInput::Display()->PixelScale(scaleX, scaleY);
            const float x = (static_cast<float>(object.GlobalX()) + static_cast<float>(object.Width()) / 2.0f) * scaleX;
            const float y =
                (static_cast<float>(object.GlobalY()) + static_cast<float>(object.Height()) / 2.0f) * scaleY;
            MCScreenInput::PixelMove(x, y, FrameSeconds);
            RunFrames(1);
            MCScreenInput::PixelButton(button, true, x, y, FrameSeconds);
            REQUIRE(taken());
            over.Open();
            MCScreenInput::PixelButton(button, false, x, y, FrameSeconds);
            over.Close();
        };

        const auto under = [](const MCGuiObject& object) { return GuiSystem().CurrentObject().get() == &object; };
        MCGuiObject& support = *map->ArtilleryButtons[SensorButton];
        HomeCommander()->SetNumSensorStrikes(Strikes);
        RunFrames(1);
        pressOn(support, SDL_BUTTON_RIGHT, [&] { return under(support); });
        CHECK(!battle.IsArmed(Sensor));
        CHECK(letGo());

        pressOn(*map, SDL_BUTTON_LEFT, [&map] { return map->MapDragging; });
        CHECK(!map->MapDragging);
        CHECK(letGo());

        // CHAT's tab, blinking for a line not read yet (a match's).
        if (MultiPlayer() != nullptr)
        {
            map->BlinkChatTab();
            MCGuiObject& blinker = *map->ChatBlinkerOff.Lock();
            pressOn(blinker, SDL_BUTTON_RIGHT, [&] { return under(blinker); });
            CHECK(letGo());
        }
    };

    // A window dragged by its title bar stays where it was dragged to, and is dragged no more.
    const auto dropsWindow = [&](const MCOver& over)
    {
        MCTest::Scope scope(std::format("a title bar, {}", over.Name));
        constexpr int32_t Width = 200;
        constexpr int32_t Height = 100;
        constexpr int32_t InFront = 90;
        constexpr int32_t Dragged = 20;
        const MCGuiHandle<MCGuiTitleWindow> window =
            MCGuiTree::MakeChild<MCGuiTitleWindow>(*ScreenWindow(), pane->GlobalX() + (pane->Width() - Width) / 2,
                                                   pane->GlobalY() + pane->Height() / 4, Width, Height);
        window->SetDepth(InFront);
        MCGuiTitleBar& bar = *window->TitleBar;
        const MCPoint grip{bar.GlobalX() + bar.Width() / 2, bar.GlobalY() + bar.Height() / 2};
        const MCPoint dropped{window->X() + Dragged, window->Y() + Dragged};
        MCScreenInput::RealMove(grip.x, grip.y);
        MCScreenInput::RealButton(true);
        REQUIRE(GuiSystem().Grabs(bar));
        MCScreenInput::RealMove(grip.x + Dragged, grip.y + Dragged);
        REQUIRE(window->Dragging());
        over.Open();
        MCScreenInput::RealButton(false);
        over.Close();
        CHECK(!window->Dragging());
        MCScreenInput::RealMove(grip.x, grip.y);
        CHECK_EQ(window->X(), dropped.x);
        CHECK_EQ(window->Y(), dropped.y);
        CHECK(letGo());
        CloseGuiObject(window);
    };

    // In front, as in play (a test's hidden window isn't).
    front(SDL_EVENT_WINDOW_FOCUS_GAINED);
    drops(menu);
    drops(question);
    drops(away);
    dropsUnheld(menu);
    dropsUnheld(away);
    dropsWindow(away);

    {
        MCTest::Scope scope("a match");
        REQUIRE(MCTestGuest::HostMatch(Port, "ANN", "HELDPRESS", 2) != nullptr);
        // CLASSIC's HUD made again, a match's: CHAT's tab for SALVAGE's.
        iface->SetStyle(MCInterfaceStyle::Modern);
        iface->SetStyle(MCInterfaceStyle::Classic);
        RunFrames(SettleFrames);
        drops(menu);
        drops(away);
        dropsUnheld(menu);
        dropsUnheld(away);

        // The view stays where it is with the mouse left at the window's edge, the match playing on behind the other
        // program; back in front, it scrolls.
        constexpr int32_t ScrollFrames = 15;
        away.Open();
        MCScreenInput::RealMove(0, pane->GlobalY() + pane->Height() / 2);
        const MCVector3D eye = Eye()->Position;
        RunFrames(ScrollFrames);
        CHECK_EQ(Eye()->Position.X, eye.X);
        CHECK_EQ(Eye()->Position.Y, eye.Y);
        away.Close();
        RunFrames(ScrollFrames);
        CHECK((Eye()->Position.X != eye.X || Eye()->Position.Y != eye.Y));
    }

    // A whole click still sends them, MENU's key in the same slow frame or not.
    for (const bool slow : {false, true})
    {
        MCTest::Scope scope(slow ? "a click and MENU in one frame" : "a click");
        stop();
        selectAll();
        MoveToSpot(movable);
        MCScreenInput::SendButton(true);

        if (slow)
        {
            MCScreenInput::SendButton(false);
            MCScreenInput::SendKeyEvent(SDL_SCANCODE_ESCAPE, true);
            MCScreenInput::SendKeyEvent(SDL_SCANCODE_ESCAPE, false);
            RunFrames(SettleFrames);
            REQUIRE(MCPauseScreen::Shows());
            menu.Close();
        }
        else
        {
            RunFrames(1);
            MCScreenInput::RealButton(false);
        }

        RunFrames(OrderFrames);
        CHECK(ordered());
        CHECK(letGo());
    }
}

/// <summary>
/// A match that ends while something is open over its pause: Preferences' changes, not yet accepted, are put back and
/// never kept (the pause's own quick change is), and LEAVE MATCH's question goes with the pause, so nothing holds the
/// keys over the results.
/// </summary>
TEST_CASE_ISOLATED("game: a match that ends under its pause keeps the pause's change, not Preferences', and leaves "
                   "no window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    StartBattle();
    MCRmlMenus& menus = MCRmlFlow::Menus();
    const auto openMatchPause = [&menus]
    {
        const MCGuiHandle<MCPauseScreen> made = menus.Mission().CreateChild<MCPauseScreen>(
            [](MCPauseScreen& pause) { pause.Back = [&pause] { pause.Resume(); }; }, true);
        REQUIRE(made->Open().has_value());
        RunFrames(SettleFrames);
        return made.Lock();
    };

    // The pause's scroll speed changed (kept as it closes), then Preferences' changed again, not accepted.
    std::shared_ptr<MCPauseScreen> pause = openMatchPause();
    REQUIRE(pause != nullptr);
    Find(*pause, "scroll-speed").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    const int quick = GScrollSpeed;
    ClickOn(Find(*pause, "all"));
    const std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OnTop<MCPrefsScreen>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(prefs != nullptr);
    prefs->ShowSection(MCSection::Display);
    RunFrames(SettleFrames);
    Find(*prefs, "scroll-speed").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    CHECK(GScrollSpeed != quick);

    // The match ends: MissionEnding resumes the pause it opened (this test opens a match's pause itself).
    pause->Resume();
    RunFrames(SettleFrames);
    CHECK(!Menus().Mission().Showing());
    CHECK_EQ(GScrollSpeed, quick);
    {
        MCFitIniFile kept;
        REQUIRE_EQ(kept.Open(MCFileSystem::ToUtf8(MCTestGame::PrefsPath())), 0);
        ReadPreferences(kept);
    }

    CHECK_EQ(GScrollSpeed, quick);

    // LEAVE MATCH's question up as the match ends: it goes with the pause.
    pause = openMatchPause();
    REQUIRE(pause != nullptr);
    ClickOn(Find(*pause, "leave"));
    REQUIRE(MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission) != nullptr);
    pause->Resume();
    RunFrames(SettleFrames);
    CHECK(!Menus().Mission().Showing());
}

namespace
{
    using TouchpadClock = MCTouchpadNotice::Clock;

    /// <summary>What the touchpad's driver leaves for a click it dropped with a key held: its press's and release's packets.</summary>
    void DroppedClick(TouchpadClock::time_point at = TouchpadClock::now())
    {
        constexpr auto PressToRelease = std::chrono::milliseconds(110);
        MCTouchpadNotice::EmptyPacket(at);
        MCTouchpadNotice::EmptyPacket(at + PressToRelease);
    }

    /// <summary>PREFS' "TouchpadNoticeSeen" as written.</summary>
    bool NoticeSeenInPrefs()
    {
        FinishPrefsWrites();
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::SettingsToWrite(PrefsFile)), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        return prefs.Read<bool>("TouchpadNoticeSeen").value_or(MCPrefsDefaults::TouchpadNoticeSeen);
    }
}

namespace
{
    /// <summary>What the system is told of the touchpad's taps while it lives, in order (iface/MCTouchpadTaps.h).</summary>
    class TapsTold
    {
    public:
        TapsTold()
        {
            MCTouchpadTaps::SetSystem(
                [this](bool through)
                {
                    Told += through ? "on " : "off ";
                    return Answer;
                });
        }

        ~TapsTold() { MCTouchpadTaps::SetSystem(nullptr); }
        TapsTold(const TapsTold&) = delete;
        TapsTold& operator=(const TapsTold&) = delete;

        /// <summary>"on " or "off " for each.</summary>
        std::string Told;
        /// <summary>What the system answers.</summary>
        MCTouchpadTaps::MCAnswer Answer = MCTouchpadTaps::MCAnswer::Taken;
    };
}

/// <summary>
/// A touchpad's taps come through with a key held in a battle, but not while a text field has the keyboard; the system
/// is told as that changes, not each frame. One that refuses is asked again a while later, so the player's setting is
/// back however it was refused; one with no such call isn't told again.
/// </summary>
TEST_CASE("touchpad taps: they come through with a key held in a battle, but not as text is typed")
{
    TapsTold taps;
    const auto frames = [](bool onBattlefield)
    {
        MCTouchpadTaps::Tend(onBattlefield);
        MCTouchpadTaps::Tend(onBattlefield);
    };

    MCInput::SetTextInput(false);
    frames(false);
    CHECK(taps.Told.empty());
    frames(true);
    CHECK_EQ(taps.Told, "on ");
    MCInput::SetTextInput(true);
    frames(true);
    CHECK_EQ(taps.Told, "on off ");
    MCInput::SetTextInput(false);
    frames(true);
    CHECK_EQ(taps.Told, "on off on ");
    frames(false);
    CHECK_EQ(taps.Told, "on off on off ");

    // Refused as a menu opens: the battle left from there, it's asked again.
    TapsTold refuses;
    const MCTouchpadTaps::Clock::time_point start = MCTouchpadTaps::Clock::now();
    MCTouchpadTaps::Tend(true, start);
    refuses.Answer = MCTouchpadTaps::MCAnswer::Refused;
    MCTouchpadTaps::Tend(false, start);
    MCTouchpadTaps::Tend(false, start + MCTouchpadTaps::AskAgainAfter / 2);
    CHECK_EQ(refuses.Told, "on off ");
    refuses.Answer = MCTouchpadTaps::MCAnswer::Taken;
    MCTouchpadTaps::Tend(false, start + MCTouchpadTaps::AskAgainAfter);
    MCTouchpadTaps::Tend(false, start + MCTouchpadTaps::AskAgainAfter * 2);
    CHECK_EQ(refuses.Told, "on off off ");

    TapsTold cannot;
    cannot.Answer = MCTouchpadTaps::MCAnswer::NoSuchCall;
    frames(true);
    frames(false);
    frames(true);
    CHECK_EQ(cannot.Told, "on ");
}

/// <summary>
/// In the game: the menus and the briefing leave the touchpad to the player's setting, the battle has its taps through,
/// its pause menu gives the setting back while it shows, and the battle's end for good.
/// </summary>
TEST_CASE_ISOLATED("game: a touchpad's taps come through with a key held from a battle's start to its end")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    TapsTold taps;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunFrames(SettleFrames);
    CHECK(taps.Told.empty());
    REQUIRE(MCTestGame::StartCampaignMission());
    RunFrames(SettleFrames);
    CHECK_EQ(taps.Told, "on ");

    for (int32_t frame = 0; frame < MostFrames && Turn <= Scenario()->StartUpTurns; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    PressEscape();
    RunFrames(SettleFrames);
    CHECK_EQ(taps.Told, "on off ");
    ClickOn(Find(*ThePause(), "resume"));
    RunFrames(SettleFrames);
    CHECK_EQ(taps.Told, "on off on ");

    // Ended on the battlefield, no menu over it: the frame that ends it gives the setting back.
    Mission()->EndScenarioRequested = -1;

    for (int32_t frame = 0; frame < MostFrames && Mission()->State != MCMissionState::Results; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    REQUIRE(Mission()->State == MCMissionState::Results);
    CHECK_EQ(taps.Told, "on off on off ");
}

#ifdef _WIN32
/// <summary>
/// Windows' own call, made both ways: Windows 11 takes both, and Windows 10 has none, which is no failure; neither
/// refuses. What this Windows does is printed: a run shows whether the call was really made.
/// </summary>
TEST_CASE("touchpad taps: Windows takes the call on and off, or has none")
{
    using enum MCTouchpadTaps::MCAnswer;
    const MCTouchpadTaps::MCAnswer on = MCLetTouchpadTapsThrough(true);
    CHECK(on != Refused);
    CHECK(MCLetTouchpadTapsThrough(false) == on);
    std::cout << std::format("  taps with a key held: {}\n", on == Taken ? "this Windows can" : "this Windows can't");
}
#endif

/// <summary>
/// The touchpad's empty packets (iface/MCTouchpadNotice.h): a press's and its release's within a second are a click
/// swallowed; one alone, or two a second apart, aren't; the pair taken, the next packet starts anew.
/// </summary>
TEST_CASE("touchpad notice: two empty packets with a key held within a second are a click swallowed")
{
    using namespace std::chrono_literals;
    MCTouchpadNotice::MCSwallowedClicks clicks;
    const TouchpadClock::time_point start = TouchpadClock::now();

    clicks.EmptyPacket(start);
    CHECK(!clicks.Waiting());
    CHECK(!clicks.Take().has_value());

    // Past the second: a press of its own, then its release (the HP's 110 ms).
    const TouchpadClock::time_point press = start + MCTouchpadNotice::PairWithin + 1ms;
    clicks.EmptyPacket(press);
    CHECK(!clicks.Waiting());
    clicks.EmptyPacket(press + 110ms);
    REQUIRE(clicks.Waiting());
    CHECK(clicks.Take() == press + 110ms);
    CHECK(!clicks.Waiting());

    clicks.EmptyPacket(press + 200ms);
    CHECK(!clicks.Waiting());
}

/// <summary>
/// A click the touchpad dropped in a battle shows the notice once, over the battlefield, suggesting palm rejection
/// turned down or a mouse: single player waits under it until OK, PREFS keeps that it was seen, and no dropped click
/// shows it again. A single empty packet shows nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a click the touchpad dropped shows its notice once over the battle, which waits until OK")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    // Never seen (the worker's PREFS may hold an earlier test's).
    TouchpadNoticeSeen = false;
    StartBattle();
    REQUIRE(!GamePaused);

    MCTouchpadNotice::EmptyPacket(TouchpadClock::now());
    RunFrames(SettleFrames);
    CHECK(!MCRmlDialogs::Shown());

    MCTouchpadNotice::EmptyPacket(TouchpadClock::now());
    RunFrames(SettleFrames);
    REQUIRE(MCTouchpadNotice::Shows());
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->Said().Text, std::string(MCTouchpadNotice::Text));
    CHECK_EQ(MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->Said().Eyebrow, std::string(MCTouchpadNotice::Eyebrow));
    CHECK(GamePaused);
    CHECK(TouchpadNoticeSeen);
    CHECK(NoticeSeenInPrefs());
    const int32_t turn = Turn;
    RunFrames(SettleFrames);
    CHECK_EQ(Turn, turn);

    // Space still held from Space + click: its repeats never press OK, which has the focus (RmlUi presses the focused
    // button on Space as on Enter).
    for (int repeat = 0; repeat < HeldKeyRepeats; ++repeat)
    {
        MCScreenInput::SendKeyEvent(SDL_SCANCODE_SPACE, true, SDL_KMOD_NONE, true);
        RunFrames(1);
    }

    MCScreenInput::RealKeyEvent(SDL_SCANCODE_SPACE, false, SDL_KMOD_NONE);
    RunFrames(SettleFrames);
    CHECK(MCRmlDialogs::Shown());
    CHECK(MCTouchpadNotice::Shows());

    // Laid out with nothing spilling or cut at the recorded frames' windows (saved with --shots).
    for (const MCWindowSize& window : FrameWindows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));
        RunFrames(SettleFrames);
        CHECK_EQ(std::format("{}x{}: {}", window.Width, window.Height, Problems(Menus().Mission())),
                 std::format("{}x{}: ", window.Width, window.Height));
        MCScreenInput::SaveWindowShot(std::format("touchpad_notice_{}x{}", window.Width, window.Height));
    }

    MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->PressMain();
    RunFrames(SettleFrames);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(!MCTouchpadNotice::Shows());
    CHECK(!GamePaused);
    CHECK(Turn > turn);

    DroppedClick();
    RunFrames(SettleFrames);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(!GamePaused);
}

/// <summary>
/// A click dropped while the pause shows waits for it to close, then the notice shows; one dropped longer ago than
/// MCTouchpadNotice::SayWithin is let go.
/// </summary>
TEST_CASE_ISOLATED("game: the touchpad notice waits for the pause, and lets an old dropped click go")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const MCTestGame::SaveGameCleanup saves;
    TouchpadNoticeSeen = false;
    StartBattle();

    // Long ago: let go.
    DroppedClick(TouchpadClock::now() - MCTouchpadNotice::SayWithin - std::chrono::seconds(1));
    RunFrames(SettleFrames);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(!TouchpadNoticeSeen);

    PressEscape();
    REQUIRE(MCPauseScreen::Shows());
    DroppedClick();
    RunFrames(SettleFrames);
    CHECK(!MCTouchpadNotice::Shows());

    ClickOn(Find(*ThePause(), "resume"));
    RunFrames(SettleFrames);
    REQUIRE(MCTouchpadNotice::Shows());
    CHECK_EQ(MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->Said().Text, std::string(MCTouchpadNotice::Text));
    CHECK(GamePaused);
    MCRmlDialogs::Dialog(MCRmlFlow::MCOn::Mission)->PressMain();
    RunFrames(SettleFrames);
    CHECK(!GamePaused);
}
