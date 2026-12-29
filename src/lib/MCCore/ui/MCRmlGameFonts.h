#pragma once

#include "ui/MCRmlLettering.h"
#include "ui/MCRmlRecorder.h"
#include "vfx/MCVfx.h"

class MCGuiFont;

namespace Rml
{
    class FontEngineInterface;
}

/// <summary>
/// Port-only (CLASSIC's words; SPEC-menus.md's INTERFACE STYLE): the game's bitmap fonts (<c>data/fonts/*.fnt</c>, the
/// 1998 screens' letters) as RmlUi font families, drawn as release 12 (0.7.3) drew them: each glyph its font's pixels,
/// or, on a view shown larger with HD art on (<see cref="Refresh"/>), its sharp redraw (platform/MCSharpText, the
/// strokes through its pixels' centres) at the view's scale. RmlUi's own font engine serves every other family (the
/// remade menus' Saira), and makes the letters of those named for the stage (<see cref="StageSuffix"/>).
/// </summary>
/// <remarks>
/// <para>A family is <c>mc-</c> and a font file's name without <c>.fnt</c> (<c>mc-white10</c>): its glyphs in their own
/// bytes' palette colours, as a font's own table draws them (MCGuiFont::WriteString). With <c>-ink</c> after it
/// (<c>mc-white10-ink</c>) every drawn pixel is the text's colour instead, as the 1998 screens' one-colour tables drew
/// theirs (FontColors). Any size: a bitmap font has one.</para>
/// <para>A font's line is its height: its ascent, no descent, so a line box as tall as the font puts the glyphs' tops at
/// the box's. A string advances by each glyph's width, as VFX drew it (VfxStringDraw).</para>
/// <para>Threads: the game's (RmlUi's).</para>
/// </remarks>
namespace MCRmlGameFonts
{
    /// <summary>The start of a game font's family name.</summary>
    inline constexpr std::string_view FamilyPrefix = "mc-";
    /// <summary>The end of a family drawn in the text's colour.</summary>
    inline constexpr std::string_view InkSuffix = "-ink";
    /// <summary>The end of a family drawn by the lettering of <see cref="MCPart::Pane"/>.</summary>
    inline constexpr std::string_view PaneSuffix = "-pane";
    /// <summary>
    /// Port-only: the end of a family of the menus' own on CLASSIC's stage (<c>Saira-stage</c>): laid out in the stage's
    /// pixels, its letters made at the size the window shows them (<see cref="SetStageScale"/>). Without it the stage's
    /// scale enlarged small letters (the user's, 29 Dec: SEAT 1's "pretty low res").
    /// </summary>
    inline constexpr std::string_view StageSuffix = "-stage";
    /// <summary>The scheme of a font's glyph picture, which the engine names and <see cref="Load"/> makes.</summary>
    inline constexpr std::string_view Scheme = "mc-font:";

    /// <summary>The font engine to give RmlUi before it starts (it lives until RmlUi has shut down).</summary>
    std::unique_ptr<Rml::FontEngineInterface> MakeEngine();

    /// <summary>
    /// The family of one of the game's fonts (<c>mc-white10</c>) for words on <paramref name="part"/>; empty for a font
    /// not loaded as one.
    /// </summary>
    std::string FamilyOf(const MCGuiFont& font, MCPart part = MCPart::Stage);

    /// <summary>Whether <paramref name="source"/> is a glyph picture's (<see cref="Scheme"/>).</summary>
    bool Names(std::string_view source);

    /// <summary>The glyph picture <paramref name="source"/> names, or why it can't be made.</summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> Load(std::string_view source);

    /// <summary>
    /// Once a frame from CLASSIC's stage (MCRmlClassic::FollowLettering): how its words are drawn, and its enlarged
    /// part's, and the palette now; the words are made again when any changed.
    /// </summary>
    void Refresh(const MCLettering& stage, const MCLettering& pane);
    /// <summary>The same with nothing enlarged.</summary>
    void Refresh(const MCLettering& lettering);
    /// <summary>
    /// Once a frame from CLASSIC's stage: the window's pixels a stage's pixel is shown over, for the families ending in
    /// <see cref="StageSuffix"/>; their words are made again when it changed.
    /// </summary>
    void SetStageScale(float scale);
    /// <summary>The scale last set (<see cref="SetStageScale"/>); 1 before CLASSIC's stage was shown.</summary>
    float StageScale();

    /// <summary>
    /// The palette as set now (8 bits a channel), the game's entries before the player's brightness; black when the
    /// display isn't up.
    /// </summary>
    std::array<MCVfxRgb, 256> PaletteNow();

    /// <summary>How the words on <paramref name="part"/> are drawn (<see cref="Refresh"/>'s).</summary>
    const MCLettering& Lettering(MCPart part = MCPart::Stage);

    /// <summary>
    /// The stage's pixels a line <paramref name="width"/> long by its glyphs' widths is drawn over: fewer where its
    /// letters are drawn smaller than their place (what stands at a line's end, as the chat's caret, is put by it).
    /// </summary>
    int WidthShown(int width, MCPart part = MCPart::Stage);

    /// <summary>The stage's pixels <paramref name="text"/> is drawn over in <paramref name="font"/>.</summary>
    int WidthShown(const MCGuiFont& font, std::string_view text);

    /// <summary>Lets go of the glyph pictures made (RmlUi's shut down; tests).</summary>
    void Forget();

    /// <summary>
    /// The characters of <paramref name="utf8"/> as a game font's table lists them: a code point under 256 its own byte
    /// (the 1998 bytes the screens pass, MCChatView::AsUtf8), any other its Windows-1252 byte (a player's name from the
    /// network: ™ 0x99), '?' for one the code page lacks.
    /// </summary>
    std::vector<uint8_t> Characters(std::string_view utf8);
}
