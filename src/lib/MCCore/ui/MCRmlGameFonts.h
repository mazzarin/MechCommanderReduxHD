#pragma once

#include "ui/MCRmlRecorder.h"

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
/// remade menus' Saira).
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
    /// <summary>The scheme of a font's glyph picture, which the engine names and <see cref="Load"/> makes.</summary>
    inline constexpr std::string_view Scheme = "mc-font:";

    /// <summary>The font engine to give RmlUi before it starts (it lives until RmlUi has shut down).</summary>
    std::unique_ptr<Rml::FontEngineInterface> MakeEngine();

    /// <summary>The family of one of the game's fonts (<c>mc-white10</c>); empty for a font not loaded as one.</summary>
    std::string FamilyOf(const MCGuiFont& font);

    /// <summary>Whether <paramref name="source"/> is a glyph picture's (<see cref="Scheme"/>).</summary>
    bool Names(std::string_view source);

    /// <summary>The glyph picture <paramref name="source"/> names, or why it can't be made.</summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> Load(std::string_view source);

    /// <summary>
    /// Once a frame from CLASSIC's stage: whether its words are drawn sharp (its view shown larger than 640x480 with HD
    /// art on, as release 12's sharp screen) and the palette now; the words are made again when either changed.
    /// </summary>
    void Refresh(bool sharp);

    /// <summary>Whether the words are drawn sharp (<see cref="Refresh"/>'s).</summary>
    bool Sharp();

    /// <summary>Lets go of the glyph pictures made (RmlUi's shut down; tests).</summary>
    void Forget();

    /// <summary>
    /// The characters of <paramref name="utf8"/> as a game font's table lists them: a code point under 256 its own byte
    /// (the 1998 bytes the screens pass, MCChatView::AsUtf8), any other its Windows-1252 byte (a player's name from the
    /// network: ™ 0x99), '?' for one the code page lacks.
    /// </summary>
    std::vector<uint8_t> Characters(std::string_view utf8);
}
