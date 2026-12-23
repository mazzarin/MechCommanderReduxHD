#pragma once

#include <cstdint>

// Port-only (CLASSIC's words, ui/MCRmlGameFonts.h): how they're drawn, which the menus' recorder follows for the labels
// painted into 1998's pictures too (MCRmlRecorder::MCLabels).
namespace MCRmlGameFonts
{
    /// <summary>How the words are drawn on a view (MCRmlGameFonts::Refresh).</summary>
    struct MCLettering
    {
        enum class MCWay
        {
            /// <summary>The font's pixels, scaled as the stage is (HD art off, or a view of 640x480).</summary>
            Pixels,
            /// <summary>The sharp redraw, strokes through the pixels' centres (MCSharpText).</summary>
            Strokes,
            /// <summary>
            /// The font's pixels, each <see cref="Times"/> whole window pixels a side, on whole window pixels: 1998's
            /// letters exactly, a little smaller than their place where the view's scale isn't whole.
            /// </summary>
            Whole,
            /// <summary>
            /// The font's pixels as shapes at the view's scale, only the window pixels an edge crosses blended: for a
            /// view so large that an edge is a small part of a stroke.
            /// </summary>
            Shapes,
        };

        MCWay Way = MCWay::Pixels;
        /// <summary>Whole: the window pixels a font pixel is a side; Shapes: the texels it's drawn with; else 1.</summary>
        int32_t Times = 1;
        /// <summary>How long a line is drawn against its place on the stage (1: as long).</summary>
        float Share = 1.0f;

        bool operator==(const MCLettering&) const = default;
    };

    /// <summary>The part of CLASSIC's stage words are on: each has its own scale, so its own lettering.</summary>
    enum class MCPart
    {
        Stage,
        /// <summary>PURCHASING's and the 'MECH BAY's right part, drawn larger past 16:9 (MCRmlClassic::PaneOf).</summary>
        Pane
    };
}
