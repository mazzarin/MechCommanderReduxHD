#pragma once

#include "logistics/MCClassicTokens.h"
#include "ui/MCRmlGameFonts.h"

#include <RmlUi/Core/Types.h>

#include <functional>
#include <string>
#include <unordered_map>
#include <utility>

/// <summary>
/// Port-only (CLASSIC's room, briefing, PURCHASING and 'MECH BAY; SPEC-menus.md's INTERFACE STYLE): the pieces CLASSIC's
/// documents (<c>ui/classic/</c>) are built of, laid out as release 12 (0.7.3) showed those screens, and each meant to be
/// swapped for a modern one on its own later.
/// </summary>
namespace MCRmlClassic
{
    /// <summary>The 1998 screens' size, in their own pixels (MCClassicTokens::Screen's).</summary>
    using MCClassicTokens::Screen::ScreenHeight;
    using MCClassicTokens::Screen::ScreenWidth;

    /// <summary>
    /// Where 0.7.3 showed its 640x480 screen in a window of <paramref name="width"/> x <paramref name="height"/>: the
    /// window's whole height (or width, when narrower than 4:3), the other side the 1998 screen's shape rounded down,
    /// centred; each side scaled on its own.
    /// </summary>
    struct MCView
    {
        int X = 0;
        int Y = 0;
        int Width = ScreenWidth;
        int Height = ScreenHeight;
    };

    /// <remarks>A stage <paramref name="stageWidth"/> wide (a page that fills a wide window) is shown the same way.</remarks>
    MCView ViewOf(int width, int height, int stageWidth = ScreenWidth);

    /// <summary>
    /// How many of the window's pixels one of the stage's is, on a stage <paramref name="stageWidth"/> wide in a window of
    /// <paramref name="window"/>.
    /// </summary>
    float PixelsAStagePixel(Rml::Vector2i window, int stageWidth);

    /// <summary>
    /// How far right and down of its place the stage is drawn, in the window's pixels, at <paramref name="scale"/> of them a
    /// stage pixel: a hair where that isn't whole. A stage's row can then start at the very middle of a window's pixel (rows
    /// 14 and 102 at 1080 lines), where a page's picture shows the row before and a picture laid over it from that row its
    /// own, so a line grew a pixel thicker where a wide page's piece starts; a hair on, that pixel is the row before's for
    /// both. The drawing alone (MCRmlRecorder::SetTransform): the mouse on a row's first pixel stays on that row.
    /// </summary>
    float DrawnOn(float scale);

    /// <summary>
    /// The width of a stage 480 tall that fills a window of <paramref name="width"/> x <paramref name="height"/> (rounded
    /// down): wider than 640 in a window wider than 4:3, else 640.
    /// </summary>
    int FillingWidth(int width, int height);

    /// <summary>
    /// The 1998 screen's pixel under (<paramref name="x"/>, <paramref name="y"/>) of a window of <paramref name="width"/>
    /// x <paramref name="height"/> (its pixels, as RmlUi's mouse reads them): where 0.7.3 took the mouse to be; on a
    /// stage <paramref name="stageWidth"/> wide, its pixel.
    /// </summary>
    std::pair<int, int> StagePoint(int width, int height, int x, int y, int stageWidth = ScreenWidth);

    /// <summary>
    /// Whether 0.7.3 drew its screen at the size it showed it (its sharp screen: HD art on, <paramref name="hd"/>, and
    /// the view larger than 640x480 both ways), else at 640x480, shown scaled.
    /// </summary>
    bool DrawnSharp(const MCView& view, bool hd);

    /// <summary>
    /// How the words are drawn on <paramref name="view"/> with HD art on or not (<paramref name="hd"/>). Not
    /// <see cref="DrawnSharp"/>: their pixels, scaled with the screen. Else 1998's own letters, their pixels a whole
    /// number of the window's, wherever that number is near the view's scale (1080, 1440 and 1600 lines); on a view of
    /// four times and more that no whole number is as near, as shapes at the full size (4K). Any other, and every one with
    /// the smooth font on (<see cref="GSmoothFont"/>): the strokes.
    /// </summary>
    MCRmlGameFonts::MCLettering LetteringOf(const MCView& view, bool hd);
    /// <summary>The same where the screen is sharp, at <paramref name="scale"/> window pixels a font pixel.</summary>
    MCRmlGameFonts::MCLettering LetteringAt(float scale);

    /// <summary>
    /// Port-only: PURCHASING's and the 'MECH BAY's right part on a stage <paramref name="stageWidth"/> wide: up to 16:9
    /// 1998's moved right; past it drawn larger by the stage's width over 16:9's, as wide as it was there (its left on a
    /// whole pixel, its scale from there to the stage's right: none of it past the window), the left column taking the
    /// rest.
    /// </summary>
    struct MCPanePlace
    {
        int Left = 0;
        double Scale = 1.0;
    };

    /// <param name="most">The scale it stops at (TRADE's part), the left column taking what's left.</param>
    MCPanePlace PaneOf(int stageWidth, double most = std::numeric_limits<double>::infinity());

    /// <summary>
    /// The lettering of every CLASSIC screen in a window of <paramref name="window"/>, for the game's fonts
    /// (MCRmlGameFonts::Refresh). By the window alone: a hidden screen's stage keeps the width it was last shown at, and
    /// two stages asking for two letterings had every word made again each frame.
    /// </summary>
    void FollowLettering(Rml::Vector2i window, bool hd);

    /// <summary>
    /// Registers CLASSIC's elements with RmlUi (after its start): <c>&lt;classic-stage&gt;</c>, the 1998 screen, laid out in
    /// its own 640x480 pixels and drawn over <see cref="ViewOf"/>'s view of the window by one transform, so its pictures
    /// and words land at 0.7.3's places, between the window's pixels where its scale isn't whole. A stage wider than 640
    /// (its <c>stage-width</c> attribute; a campaign page in a wide window) is shown the same way, the window's whole height. Each frame it tells
    /// the game's fonts (ui/MCRmlGameFonts) whether its words are sharp, <paramref name="hd"/> saying whether HD art is
    /// on. <c>&lt;classic-carried&gt;</c> is a box on it that a drag carries (<c>drag: clone</c>): the copy under the
    /// pointer is drawn at the stage's scale.
    /// </summary>
    void Register(std::function<bool()> hd);

    /// <summary>
    /// Adds CLASSIC's tokens (MCClassicTokens::CssTokens) to <paramref name="tokens"/>, the menus' (MCRmlFiles's), so
    /// ui/classic's sheets and documents get them written in as they're read: a number bare, a colour as "#rrggbb".
    /// </summary>
    void AddTokens(std::unordered_map<std::string, std::string>& tokens);
}
