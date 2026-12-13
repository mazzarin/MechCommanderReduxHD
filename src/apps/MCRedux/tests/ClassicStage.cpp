#include "stdafx.h"
#include "ClassicStage.h"
#include "ScreenInput.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCClassicTokens.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Context.h>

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

void MCClassicStage::StageClick(int32_t x, int32_t y, bool centred)
{
    const auto [px, py] = OnStage(x, y, centred);
    PixelMove(px, py, Frame);
    PixelButton(LeftButton, true, px, py, Frame);
    PixelButton(LeftButton, false, px, py, Frame);
}

void MCClassicStage::StageDrag(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t steps)
{
    const auto [ax, ay] = OnStage(x0, y0);
    PixelMove(ax, ay, Frame);
    PixelButton(LeftButton, true, ax, ay, Frame);

    for (int32_t step = 1; step <= steps; ++step)
    {
        StageMove(x0 + (x1 - x0) * step / steps, y0 + (y1 - y0) * step / steps);
    }

    const auto [bx, by] = OnStage(x1, y1);
    PixelButton(LeftButton, false, bx, by, Frame);
}

std::pair<int32_t, int32_t> MCClassicStage::OnFirstRow(int32_t x, int32_t y)
{
    return {MCClassicTokens::MechBay::UnitsLeft + x, MCClassicTokens::MechBay::UnitsTop + y};
}
