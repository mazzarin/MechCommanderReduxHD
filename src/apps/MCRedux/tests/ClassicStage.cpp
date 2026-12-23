#include "stdafx.h"
#include "ClassicStage.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCClassicTokens.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/SystemInterface.h>

#include <algorithm>

using namespace MCScreenInput;

namespace
{
    /// <summary>
    /// Where CLASSIC's campaign page puts its right part (1998's right of x 0xd2, below the bar's row) now: its left on
    /// the stage and its scale (more than 1 on PURCHASING and the 'MECH BAY past 16:9), and the rows of 1998's it cuts
    /// off at the stage's bottom; 1998's on any other screen.
    /// </summary>
    struct MCPanePlace
    {
        int32_t Left = MCClassicTokens::Screen::PaneLeft;
        double Scale = 1.0;
        int32_t Cut = 0;
    };

    MCPanePlace PanePlace()
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();

        if (!screen.has_value())
        {
            return {};
        }

        const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
        return classic.has_value() ? MCPanePlace{.Left = classic->get().PaneLeft(),
                                                 .Scale = classic->get().PaneScale(),
                                                 .Cut = classic->get().PaneCut()}
                                   : MCPanePlace{};
    }

    /// <summary>
    /// Where a wide campaign page moves a point of release 12's 640x480 screen: its left column's own (left of its panes'
    /// columns) stays, the rest moves right by the left column's extra width; its right part's (right of
    /// MCClassicTokens::Screen::PaneLeft, below the bar's row) is drawn larger past 16:9 on PURCHASING and the 'MECH BAY.
    /// </summary>
    constexpr int32_t WideSplit = 176;
}

std::pair<int32_t, int32_t> MCClassicStage::WindowPixels()
{
    const Rml::Vector2i size = MCRmlFlow::Menus().Menus().Context().GetDimensions();
    return {size.x, size.y};
}

int32_t MCClassicStage::StageExtra()
{
    const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();

    if (!screen.has_value())
    {
        return 0;
    }

    const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
    return classic.has_value() ? classic->get().Extra() : 0;
}

int32_t MCClassicStage::PaneCut()
{
    return PanePlace().Cut;
}

int32_t MCClassicStage::AbovePaneCut(int32_t y)
{
    constexpr int32_t Margin = 8;
    return std::min(y, MCRmlClassic::ScreenHeight - PanePlace().Cut - Margin);
}

std::pair<float, float> MCClassicStage::OnStage(int32_t x, int32_t y, bool centred)
{
    const auto [width, height] = WindowPixels();
    const int32_t extra = StageExtra();
    const int32_t stageWidth = MCRmlClassic::ScreenWidth + extra;
    const MCPanePlace pane = PanePlace();
    // The pixel's middle on the stage.
    double stageX = static_cast<double>(x) + 0.5;
    double stageY = static_cast<double>(y) + 0.5;

    if (centred)
    {
        stageX += extra / 2;
    }
    else if (x >= MCClassicTokens::Screen::PaneLeft && y >= MCClassicTokens::Screen::PaneTop)
    {
        stageX = pane.Left + (stageX - MCClassicTokens::Screen::PaneLeft) * pane.Scale;
        stageY = MCClassicTokens::Screen::PaneTop + (stageY - MCClassicTokens::Screen::PaneTop) * pane.Scale;
    }
    else if (x >= WideSplit)
    {
        stageX += pane.Left - MCClassicTokens::Screen::PaneLeft;
    }

    const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(width, height, stageWidth);
    return {static_cast<float>(view.X + stageX * view.Width / stageWidth),
            static_cast<float>(view.Y + stageY * view.Height / MCRmlClassic::ScreenHeight)};
}

void MCClassicStage::StageMove(int32_t x, int32_t y)
{
    const auto [px, py] = OnStage(x, y);
    PixelMove(px, py, Frame);
}

namespace
{
    /// <summary>The mouse's <paramref name="button"/> pressed and let go at a stage pixel, moved there first.</summary>
    void PressAt(uint8_t button, int32_t x, int32_t y, bool centred)
    {
        const auto [px, py] = MCClassicStage::OnStage(x, y, centred);
        PixelMove(px, py, MCClassicStage::Frame);
        PixelButton(button, true, px, py, MCClassicStage::Frame);
        PixelButton(button, false, px, py, MCClassicStage::Frame);
    }
}

void MCClassicStage::StageClick(int32_t x, int32_t y, bool centred)
{
    PressAt(LeftButton, x, y, centred);
}

void MCClassicStage::StageRightClick(int32_t x, int32_t y)
{
    PressAt(SDL_BUTTON_RIGHT, x, y, false);
}

void MCClassicStage::StageDrag(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t steps, bool release)
{
    const auto [ax, ay] = OnStage(x0, y0);
    PixelMove(ax, ay, Frame);
    PixelButton(LeftButton, true, ax, ay, Frame);

    for (int32_t step = 1; step <= steps; ++step)
    {
        StageMove(x0 + (x1 - x0) * step / steps, y0 + (y1 - y0) * step / steps);
    }

    if (release)
    {
        StageLetGo(x1, y1);
    }
}

void MCClassicStage::StageLetGo(int32_t x, int32_t y)
{
    const auto [px, py] = OnStage(x, y);
    PixelButton(LeftButton, false, px, py, Frame);
}

std::pair<int32_t, int32_t> MCClassicStage::OnFirstRow(int32_t x, int32_t y)
{
    return {MCClassicTokens::MechBay::UnitsLeft + x, MCClassicTokens::MechBay::UnitsTop + y};
}

MCClassicStage::MCScrollClock::MCScrollClock() : _Now(Rml::GetSystemInterface()->GetElapsedTime())
{
    MCRmlMenus::Running()->get().SetClock([this] { return _Now; });
}

MCClassicStage::MCScrollClock::~MCScrollClock()
{
    MCRmlMenus::Running()->get().SetClock({});
}

void MCClassicStage::MCScrollClock::Run(double seconds)
{
    constexpr int32_t Frames = 20;

    for (int32_t frame = 0; frame < Frames; ++frame)
    {
        _Now += seconds / Frames;
        MCTestGame::RunFrame(Frame);
    }
}

void MCClassicStage::CheckScrolls(std::pair<float, float> at, float step, const std::function<int32_t()>& offset)
{
    constexpr int32_t Notches = 2;
    constexpr int32_t AllNotches = 400;
    // How far the mouse goes from where the wheel was pressed, and a finger along the list (less than any list has), in dp.
    constexpr float Away = 70.0f;
    constexpr float Dragged = 40.0f;
    constexpr int32_t Steps = 6;
    constexpr double StepSeconds = 0.02;
    constexpr double Rest = 0.25;
    const auto [x, y] = at;
    const float unit = MCRmlFlow::Menus().Menus().Unit();
    const int32_t start = offset();
    // From its top a list goes down, from its end (a chat's) up.
    const int32_t way = start == 0 ? 1 : -1;
    const float away = static_cast<float>(way) * Away * unit;
    const auto gone = [&] { return (offset() - start) * way; };
    MCScrollClock clock;

    PixelMove(x, y, Frame);
    RealWheel(-way * Notches);
    clock.Run(Rest);
    {
        const MCTest::Scope scope("the wheel turned");
        CHECK(gone() > 0);
        RealWheel(way * AllNotches);
        clock.Run(Rest);
        CHECK_EQ(offset(), start);
    }

    {
        const MCTest::Scope scope("the wheel pressed and the mouse moved");
        PixelButton(SDL_BUTTON_MIDDLE, true, x, y, Frame);
        clock.Run(Rest);
        CHECK_EQ(offset(), start);
        PixelMove(x, y + away, Frame);
        clock.Run(Rest);
        const int32_t soon = gone();
        CHECK(soon > 0);
        PixelButton(SDL_BUTTON_MIDDLE, false, x, y + away, Frame);
        const int32_t stopped = offset();
        clock.Run(Rest);
        CHECK_EQ(offset(), stopped);
    }

    {
        const MCTest::Scope scope("the wheel clicked and the mouse moved");
        PixelMove(x, y, Frame);
        PixelButton(SDL_BUTTON_MIDDLE, true, x, y, Frame);
        PixelButton(SDL_BUTTON_MIDDLE, false, x, y, Frame);
        PixelMove(x, y - away, Frame);
        clock.Run(2 * Rest);
        CHECK_EQ(offset(), start);
        PixelButton(SDL_BUTTON_MIDDLE, true, x, y - away, Frame);
        PixelButton(SDL_BUTTON_MIDDLE, false, x, y - away, Frame);
        PixelMove(x, y + away, Frame);
        clock.Run(Rest);
        CHECK_EQ(offset(), start);
    }

    {
        // Moved sideways it's held, though a list doesn't go sideways: let go, it's over, a frame seen between or none.
        const MCTest::Scope scope("the wheel pressed and the mouse moved sideways");

        for (const bool seen : {true, false})
        {
            PixelMove(x, y, Frame);
            PixelButton(SDL_BUTTON_MIDDLE, true, x, y, Frame);

            if (seen)
            {
                PixelMove(x + std::abs(away), y, Frame);
                clock.Run(Rest);
            }

            PixelButton(SDL_BUTTON_MIDDLE, false, x + std::abs(away), y, Frame);
            PixelMove(x, y + away, Frame);
            clock.Run(Rest);
            CHECK_EQ(offset(), start);
        }
    }

    {
        // Turned, it only stops what it did pressed; the window left for another, the same.
        const MCTest::Scope scope("the wheel clicked, then turned or the window left");

        for (const bool turned : {true, false})
        {
            PixelMove(x, y, Frame);
            PixelButton(SDL_BUTTON_MIDDLE, true, x, y, Frame);
            PixelButton(SDL_BUTTON_MIDDLE, false, x, y, Frame);
            PixelMove(x, y + away, Frame);
            clock.Run(Rest);
            CHECK(gone() > 0);
            const int32_t stopped = offset();

            if (turned)
            {
                RealWheel(-way);
            }
            else
            {
                SDL_Event left{};
                left.type = SDL_EVENT_WINDOW_FOCUS_LOST;
                static_cast<void>(MCRmlFlow::Menus().Menus().HandleEvent(left));
            }

            clock.Run(Rest);
            CHECK_EQ(offset(), stopped);
            PixelMove(x, y, Frame);
            RealWheel(way * AllNotches);
            clock.Run(Rest);
            CHECK_EQ(offset(), start);
        }
    }

    {
        // The list goes with the finger, and stays where the finger leaves it after a rest.
        const MCTest::Scope scope("a finger");
        const MCTouchScreen touchScreen;
        const float drag = -static_cast<float>(way) * Dragged * unit;
        PixelFinger(SDL_EVENT_FINGER_DOWN, x, y, Frame);

        for (int32_t move = 1; move <= Steps; ++move)
        {
            clock.Add(StepSeconds);
            PixelFinger(SDL_EVENT_FINGER_MOTION, x, y + drag * static_cast<float>(move) / Steps, Frame);
        }

        // As far as the finger went, to the step.
        CHECK(gone() > 0);
        CHECK(std::abs(static_cast<float>(gone()) * step - Dragged * unit) <= step);
        clock.Run(Rest);
        PixelFinger(SDL_EVENT_FINGER_UP, x, y + drag, Frame);
        const int32_t left = offset();
        clock.Run(Rest);
        CHECK_EQ(offset(), left);
    }

    PixelMove(x, y, Frame);
    RealWheel(way * AllNotches);
    clock.Run(Rest);
    CHECK_EQ(offset(), start);
}
