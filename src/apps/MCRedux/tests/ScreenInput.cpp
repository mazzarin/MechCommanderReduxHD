#include "stdafx.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiInput.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCUpdateDisplay.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCUtf8Path.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/SystemInterface.h>

namespace
{
    /// <summary>With --shots, <paramref name="save"/> of the display writes <paramref name="name"/>.png there.</summary>
    void SaveWith(const std::string& name,
                  std::expected<void, std::string> (MCDisplay::*save)(const std::filesystem::path&))
    {
        const std::optional<std::string_view> shots = MCTest::Option("shots");

        if (!shots || MCInput::Display() == nullptr)
        {
            return;
        }

        if (auto saved = (MCInput::Display().get()->*save)(MCFileSystem::FromUtf8(*shots) / (name + ".png")); !saved)
        {
            std::printf("  %s: %s\n", name.c_str(), saved.error().c_str());
        }
    }
}

namespace MCScreenInput
{
    uint32_t ScreenHash()
    {
        const MCWindow& screen = ScreenPort()->Bitmap();
        uint32_t hash = 0x811c9dc5;
        hash = (hash ^ static_cast<uint32_t>(screen.XMax + 1)) * 0x01000193;
        hash = (hash ^ static_cast<uint32_t>(screen.YMax + 1)) * 0x01000193;

        for (const uint8_t pixel : ShownScreen())
        {
            hash = (hash ^ pixel) * 0x01000193;
        }

        return hash;
    }

    std::vector<uint8_t> ShownScreen()
    {
        const MCWindow& screen = ScreenPort()->Bitmap();
        const size_t size = static_cast<size_t>(screen.XMax + 1) * static_cast<size_t>(screen.YMax + 1);
        std::vector<uint8_t> shown;

        if (MCInput::Display() != nullptr && MCInput::Display()->Screen().Pixels == screen.Pixels)
        {
            shown = MCInput::Display()->ComposeScreen();
        }
        else
        {
            shown.assign(screen.Pixels.get(), screen.Pixels.get() + size);
        }

        shown.resize(size);
        return shown;
    }

    void SaveShot(const std::string& name, uint32_t hash)
    {
        const std::optional<std::string_view> shots = MCTest::Option("shots");

        if (!shots || MCInput::Display() == nullptr)
        {
            return;
        }

        static_cast<void>(MCInput::Display()->SaveScreenshot(MCFileSystem::FromUtf8(*shots) / (name + ".bmp")));
        std::printf("  %s: 0x%08x\n", name.c_str(), hash);
    }

    void SaveShownShot(const std::string& name)
    {
        SaveWith(name, &MCDisplay::SaveShownScreenshot);
    }

    void SaveWindowShot(const std::string& name)
    {
        SaveWith(name, &MCDisplay::SaveWindowScreenshot);
    }

    void SendMouse(int32_t type, int32_t x, int32_t y, bool leftHeld, bool shift)
    {
        // A motion event moves the game's cursor without warping the real mouse (SetCursorPos would).
        if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
        {
            SDL_Event motion{};
            motion.type = SDL_EVENT_MOUSE_MOTION;
            motion.motion.windowID = SDL_GetWindowID(&display->Window());
            display->LogicalToWindow(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, motion.motion.x,
                                     motion.motion.y);
            MCInput::HandleEvent(motion);
        }

        MouseScreenX = x;
        MouseScreenY = y;
        OldMouseX = x;
        OldMouseY = y;
        MCGuiEvent event;
        event.Clear();
        event.Type = static_cast<uint8_t>(type);
        event.X = x;
        event.Y = y;
        event.LeftButton = type == 1 ? 0xff : (leftHeld ? 1 : 0);
        event.ShiftKey = shift ? 1 : 0;
        // CheckMouse, run each frame, sees no button held and no move, so it adds no events of its own.
        DispatchGuiEvent(event);
    }

    void Click(int32_t x, int32_t y, bool shift)
    {
        SendMouse(7, x, y, false, shift);
        SendMouse(1, x, y, true, shift);
        MCTestGame::RunFrame(1.0f / 15.0f);
        SendMouse(4, x, y, false, shift);
    }

    void Drag(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
    {
        SendMouse(7, x0, y0, false);
        SendMouse(1, x0, y0, true);
        MCTestGame::RunFrame(1.0f / 15.0f);

        for (int32_t step = 1; step <= 8; step++)
        {
            SendMouse(7, x0 + (x1 - x0) * step / 8, y0 + (y1 - y0) * step / 8, true);
            MCTestGame::RunFrame(1.0f / 15.0f);
        }

        SendMouse(4, x1, y1, false);
    }

    void SendKey(uint8_t key)
    {
        MCGuiEvent event;
        event.Clear();
        event.Type = 10;
        event.Key = key;
        DispatchGuiEvent(event);
    }

    void RealMove(int32_t x, int32_t y)
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(&display->Window());
        display->LogicalToWindow(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, motion.motion.x,
                                 motion.motion.y);
        MCInput::HandleEvent(motion);
        // The first frame's UpdateDisplay reads the cursor; the second's CheckMouse sends the move.
        MCTestGame::RunFrame(1.0f / 15.0f);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    void RealButton(bool down)
    {
        SendButton(down);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    void SendButton(bool down)
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        SDL_Event button{};
        button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        button.button.windowID = SDL_GetWindowID(&display->Window());
        button.button.button = SDL_BUTTON_LEFT;
        button.button.down = down;
        button.button.clicks = 1;
        display->LogicalToWindow(static_cast<float>(MouseScreenX) + 0.5f, static_cast<float>(MouseScreenY) + 0.5f,
                                 button.button.x, button.button.y);
        MCInput::HandleEvent(button);
    }

    /// <summary>The window's points a pixel (SDL's events are in points).</summary>
    static float PointsPerPixel()
    {
        const float density = SDL_GetWindowPixelDensity(&MCInput::Display()->Window());
        return density > 0.0f ? 1.0f / density : 1.0f;
    }

    void PixelMove(float x, float y, float frame)
    {
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        motion.motion.x = x * PointsPerPixel();
        motion.motion.y = y * PointsPerPixel();
        MCInput::HandleEvent(motion);
        MCTestGame::RunFrame(frame);
    }

    void PixelButton(uint8_t button, bool down, float x, float y, float frame, uint8_t clicks)
    {
        SDL_Event press{};
        press.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        press.button.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        press.button.button = button;
        press.button.down = down;
        press.button.clicks = clicks;
        press.button.x = x * PointsPerPixel();
        press.button.y = y * PointsPerPixel();
        MCInput::HandleEvent(press);
        MCTestGame::RunFrame(frame);
    }

    void PixelFinger(uint32_t type, float x, float y, float frame)
    {
        SDL_Window& window = MCInput::Display()->Window();
        int width = 0;
        int height = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&window, &width, &height));
        SDL_Event event{};
        event.type = type;
        event.tfinger.touchID = SDL_MOUSE_TOUCHID;
        event.tfinger.fingerID = 1;
        event.tfinger.windowID = SDL_GetWindowID(&window);
        event.tfinger.x = x / static_cast<float>(width);
        event.tfinger.y = y / static_cast<float>(height);
        // When it was touched, by the menus' clock (a test's own, when it has one).
        event.tfinger.timestamp =
            static_cast<uint64_t>(Rml::GetSystemInterface()->GetElapsedTime() * static_cast<double>(SDL_NS_PER_SECOND));
        MCInput::HandleEvent(event);
        MCTestGame::RunFrame(frame);
    }

    MCTouchScreen::MCTouchScreen()
    {
        REQUIRE(SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1"));
        REQUIRE_EQ(SDL_GetTouchDeviceType(SDL_MOUSE_TOUCHID), SDL_TOUCH_DEVICE_DIRECT);
    }

    MCTouchScreen::~MCTouchScreen()
    {
        CHECK(SDL_ResetHint(SDL_HINT_MOUSE_TOUCH_EVENTS));
    }

    void RealClick(int32_t x, int32_t y)
    {
        RealMove(x, y);
        RealButton(true);
        RealButton(false);
    }

    void RealKey(SDL_Scancode scancode, SDL_Keymod mod)
    {
        RealKeyEvent(scancode, true, mod);
        RealKeyEvent(scancode, false, mod);
    }

    void RealKeyEvent(SDL_Scancode scancode, bool down, SDL_Keymod mod)
    {
        SendKeyEvent(scancode, down, mod);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    void SendKeyEvent(SDL_Scancode scancode, bool down, SDL_Keymod mod, bool repeat)
    {
        SDL_Event key{};
        key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        key.key.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        key.key.scancode = scancode;
        key.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
        key.key.mod = mod;
        key.key.down = down;
        key.key.repeat = repeat;
        MCInput::HandleEvent(key);
    }

    void RealChord(SDL_Scancode modifier, SDL_Keymod mod, SDL_Scancode scancode)
    {
        RealKeyEvent(modifier, true, mod);
        RealKeyEvent(scancode, true, mod);
        RealKeyEvent(scancode, false, mod);
        RealKeyEvent(modifier, false, SDL_KMOD_NONE);
    }

    void RealWheel(int32_t notches)
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        SDL_Event wheel{};
        wheel.type = SDL_EVENT_MOUSE_WHEEL;
        wheel.wheel.windowID = SDL_GetWindowID(&display->Window());
        wheel.wheel.y = static_cast<float>(notches);
        wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        display->LogicalToWindow(static_cast<float>(MouseScreenX) + 0.5f, static_cast<float>(MouseScreenY) + 0.5f,
                                 wheel.wheel.mouse_x, wheel.wheel.mouse_y);
        MCInput::HandleEvent(wheel);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }
}
