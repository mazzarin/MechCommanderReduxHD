#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): what release 12 (0.7.3) drew by hand on its logistics screens
// (a unit's tile, the unit box, the weight bar), kept as a list of things drawn in order for CLASSIC's documents
// (ui/classic/) to draw where it drew them: a box filled in one of the logistics palette's colours, a picture, words in
// one of the game's fonts, each cut to the box it was drawn in (a pane's view, a port's edge). Each part of a screen
// keeps its own list (its element in the document), so a part can be swapped for a modern one on its own.

#include "ui/MCRmlArt.h"
#include "ui/MCRmlLettering.h"
#include "vfx/MCVfx.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class MCGuiFont;
class MCRmlModel;

/// <summary>
/// A thing drawn: its kind, the box on the 1998 screen it shows in (what lies past it isn't drawn), and what it draws
/// there: a fill fills the box; a picture or words are placed in it from (<see cref="InX"/>, <see cref="InY"/>).
/// </summary>
struct MCDrawn
{
    /// <summary><see cref="MCPainter::FillKind"/>, <see cref="MCPainter::PictureKind"/> or <see cref="MCPainter::TextKind"/>.</summary>
    int Kind = 0;
    int X = 0;
    int Y = 0;
    int CutWidth = 0;
    int CutHeight = 0;
    /// <summary>A picture's or the words' top left in the box: 0, or less where the box cuts them at its top or left.</summary>
    int InX = 0;
    int InY = 0;
    /// <summary>A picture's size, or the words' height (their font's).</summary>
    int Width = 0;
    int Height = 0;
    /// <summary>A fill's colour ("#rrggbb"); <see cref="MCPainter::NoColour"/> for the rest.</summary>
    std::string Colour;
    /// <summary>A picture's source (<c>art:logart/lsbdf07</c>).</summary>
    std::string Source;
    /// <summary>
    /// Port-only: a picture's tint ("#rrggbb"), its colours times it, in a document whose list draws it (results.rml's
    /// tabs, <c>data-style-image-color</c>); white: as it is.
    /// </summary>
    std::string Tint{"#ffffff"};
    /// <summary>Words' font family (<c>mc-green</c>) and the words.</summary>
    std::string Family;
    std::string Text;
    /// <summary>
    /// Port-only: the inline styles the document gives its box, its picture and its words, made from the rest
    /// (<see cref="MCPainter::Style"/>), each one bound value: RmlUi keeps a view for each value a list's row names, each
    /// listed under the list's name, and a list's new rows, each naming a dozen and more, were slow to make in a list of
    /// hundreds (PURCHASING's first show: 0.2 s). Whole styles, not numbers bound to each property (data-style-left):
    /// RmlUi reads every view of a list whenever it changes, and its style view compares the property as it holds it
    /// with the bound words (123 with 123px), so it would set every property of every row again; a style is set only when
    /// its words differ. What isn't drawn (padding, a fill's picture and words) has one short style, hidden, alike in
    /// every row, which RmlUi neither parses again nor lays out.
    /// </summary>
    std::string BoxStyle;
    std::string PictureStyle;
    std::string TextStyle;
    /// <summary>
    /// Port-only: whether the box cuts what's drawn in it (the documents' <c>clip</c>): a picture or words reaching past
    /// it, or, on the software renderer, touching its right or bottom edge (<see cref="MCPainter::CutsContent"/>). The
    /// rest draw as cut without a clip, which RmlUi made for every box each frame (perf-092).
    /// </summary>
    bool Clips = false;

    bool operator==(const MCDrawn&) const = default;
};

/// <summary>Draws into a list of <see cref="MCDrawn"/> as release 12's paint functions drew into a picture.</summary>
class MCPainter
{
public:
    static constexpr int FillKind = 0;
    static constexpr int PictureKind = 1;
    static constexpr int TextKind = 2;
    /// <summary>How far right of their left words reach when nothing cuts them (past the 640-pixel screen).</summary>
    static constexpr int Uncut = 1024;
    /// <summary>The colour of what isn't a fill (its box shows only what's in it).</summary>
    static constexpr std::string_view NoColour = "transparent";

    /// <summary>Port-only: how the menus draw a box's edges (<see cref="CutsContent"/>).</summary>
    enum class MCEdges
    {
        /// <summary>As the window's renderer draws them: <see cref="Exact"/> on the GPU, else <see cref="WholePixels"/>.</summary>
        Shown,
        /// <summary>Where they lie, between window pixels (the GPU's CLASSIC draws, MCUiDraw::Exact).</summary>
        Exact,
        /// <summary>On whole window pixels (the software renderer's).</summary>
        WholePixels
    };

    /// <summary>
    /// A painter adding to <paramref name="drawn"/>, its (0, 0) at (<paramref name="left"/>, <paramref name="top"/>), for
    /// menus drawing boxes' edges as <paramref name="edges"/> says.
    /// </summary>
    explicit MCPainter(std::vector<MCDrawn>& drawn, int left = 0, int top = 0, MCEdges edges = MCEdges::Shown);

    /// <summary>A painter on the same list with its (0, 0) at (<paramref name="left"/>, <paramref name="top"/>) of this one's (a block).</summary>
    MCPainter At(int left, int top) const;
    /// <summary>
    /// A painter on the same list, at the same (0, 0), that draws nothing outside the box <paramref name="width"/> x
    /// <paramref name="height"/> at (<paramref name="x"/>, <paramref name="y"/>) (and this one's): a pane's view.
    /// </summary>
    MCPainter Clipped(int x, int y, int width, int height) const;
    /// <summary>
    /// Port-only: a painter on the same list for the part of the stage that is drawn larger past 16:9 (the documents'
    /// <c>pane</c>): its words by that part's lettering.
    /// </summary>
    MCPainter OnPane() const;
    /// <summary>The part of the stage its words are on.</summary>
    MCRmlGameFonts::MCPart Part() const { return _Part; }

    /// <summary>A box <paramref name="width"/> x <paramref name="height"/> filled in palette entry <paramref name="colour"/>.</summary>
    void Fill(int x, int y, int width, int height, uint8_t colour);
    /// <summary>
    /// Port-only: a box filled in <paramref name="colour"/> ("#rrggbb"), one the logistics palette hasn't: the battle's
    /// (MCRmlGameFonts::PaletteNow).
    /// </summary>
    void Fill(int x, int y, int width, int height, std::string colour);
    /// <summary>A line from one end to the other, both drawn, as VfxLineDraw drew it (slanted too).</summary>
    void Line(int x0, int y0, int x1, int y1, uint8_t colour);
    void Pixel(int x, int y, uint8_t colour);
    /// <summary>
    /// Release 12's Darken of a box <paramref name="width"/> x <paramref name="height"/> (its LogisticFadetable over
    /// what's drawn there), as its GPU drew it: <see cref="FadeOverColour"/> over the box.
    /// </summary>
    void Shade(int x, int y, int width, int height);
    /// <summary>
    /// A picture at its 1998 size (RmlUi's own would be scaled by the menus' unit), cut to <paramref name="cutWidth"/> x
    /// <paramref name="cutHeight"/> from its top left (none: its size).
    /// </summary>
    void Picture(int x, int y, int width, int height, std::string_view source, int cutWidth = 0, int cutHeight = 0);
    /// <summary>Port-only: a picture at its size, tinted (<see cref="MCDrawn::Tint"/>).</summary>
    void PictureTinted(int x, int y, int width, int height, std::string_view source, std::string tint);

    /// <summary>
    /// Port-only: a band of a picture's rows for a stage wider than 640 (a page's left column taking the extra width): its
    /// rows <see cref="Top"/> to <see cref="Bottom"/>, and its slice, a stretch alike across (a bar's metal, a header's,
    /// a pane's black between its edges), repeated across the extra width.
    /// </summary>
    struct MCBand
    {
        int Top = 0;
        int Bottom = 0;
        int SliceLeft = 0;
        int SliceWidth = 0;
        /// <summary>
        /// Port-only (the user's, 9 Dec): the app's picture drawn across the extra width in place of the slice repeated, its
        /// materials never repeating (tools/upscale/wide_pieces.py with HD art; wide_1998.py without, and with an earlier
        /// pack's, the user's, 17 Dec: "its the same patch repeated which looks awful"): from the slice's left on to
        /// <see cref="Through"/>, where the slice's stretch of the picture ends at an edge of its art, and as much
        /// further as the extra width, its first <see cref="PieceFeather"/> pixels fading in over the slice. None: the
        /// slice repeated. As the menus' files name it (<c>art/wide_lsbbk00_14.png</c>): drawn for retail's
        /// page alone, through MCRmlArt::WideScheme, which draws a fan campaign's own page's own piece (the user's, 13
        /// Dec), else nothing over the page's own slices.
        /// </summary>
        std::string_view Piece{};
        int Through = 0;
        /// <summary>
        /// Where a header's piece starts instead, unfaded: its bar's left end, its words drawn in it (a fade's join in
        /// brushed metal showed, the user's, 9 Dec: "a very obvious seam"). None: the slice's left, fading in.
        /// </summary>
        std::optional<int> PieceLeft{};
        /// <summary>Its key among the page's wide pieces (MCRmlArt::MCWide::Top) when it isn't its top row.</summary>
        std::optional<int> Key{};
        /// <summary>
        /// Port-only (the user's, 29 Dec: "that mismatched texture on the right"): where a header's metal meets the page's
        /// frame, past <see cref="Through"/>. Today's HD page's piece goes on to it over the page's own last metal: another
        /// brushed metal, a seam down the bar, and under it a grey smear HD art made of the tab's hole in 1998's picture.
        /// The other pages' end pieces are cut from the page's own metal. None: the piece ends at Through.
        /// </summary>
        int Frame = 0;
    };

    /// <summary>A band's piece's width past its <see cref="MCBand::Through"/> (past the widest stage's extra width; past
    /// it the piece again), and its left's fade.</summary>
    static constexpr int PieceExtra = 1100;
    static constexpr int PieceFeather = 4;
    /// <summary>
    /// Port-only (the user's, 13 Dec): a band's end piece, the page's own last <see cref="EndFeather"/> columns before
    /// its Through fading in over the piece where the page goes on (a fan campaign's own, by the key
    /// <see cref="EndKey"/> of its band's; the app's of 1998's pixels and an earlier pack's, <see cref="EndPiece"/>;
    /// today's pack's piece goes on to <see cref="MCBand::Frame"/> instead): a seam showed where a header's piece met the
    /// page's own end of it.
    /// </summary>
    static constexpr int EndFeather = 8;
    static constexpr int EndKeyBase = -1000;
    static constexpr int EndKey(int key) { return EndKeyBase - key; }
    static constexpr std::string_view EndMark = "_end";
    /// <summary>The app's end piece of <paramref name="piece"/>: <c>art/wide_lspbk00_88_end.png</c>.</summary>
    static std::string EndPiece(std::string_view piece);

    /// <summary>
    /// Port-only: a picture <paramref name="width"/> x <paramref name="height"/> at (<paramref name="x"/>,
    /// <paramref name="y"/>) drawn <paramref name="extra"/> wider, its rows <paramref name="band"/>'s (from the picture's
    /// top): its part left of the slice, the slice repeated across the extra width, then its rest from the slice on.
    /// The band's piece over the extra width (<see cref="PicturePieced"/>): the app's when the picture is
    /// <paramref name="retail"/>, retail's page the app's pieces are cut from (MCRmlArt::MCRetailPage).
    /// </summary>
    void PictureWidened(int x, int y, int width, int height, std::string_view source, int extra, const MCBand& band,
                        MCRmlArt::MCRetailPage retail = NoRetail) const;
    /// <summary>No retail page: a band with no piece.</summary>
    static constexpr MCRmlArt::MCRetailPage NoRetail{};
    /// <summary>
    /// Port-only: <see cref="PictureWidened"/>'s slices with the band's piece over them across the extra width
    /// (MCRmlArt::WideScheme: the pack's for this page, the app's for retail's as it's drawn, else clear: the page's own
    /// slices show).
    /// </summary>
    void PicturePieced(int x, int y, int width, int height, std::string_view source, int extra, const MCBand& band,
                       MCRmlArt::MCRetailPage retail) const;
    /// <summary>
    /// Port-only: the band's piece alone, and its end piece, over a picture at (<paramref name="x"/>,
    /// <paramref name="y"/>) drawn <paramref name="extra"/> wider at the band's slice.
    /// </summary>
    void WidePiece(int x, int y, std::string_view source, int extra, const MCBand& band,
                   MCRmlArt::MCRetailPage retail) const;
    /// <summary>The 1998 width of <paramref name="band"/>'s piece (from its left to past its Through).</summary>
    static int PieceWidth(const MCBand& band);
    /// <summary>
    /// Port-only: a slice of a picture (a stretch alike across from <see cref="SliceLeft"/>) repeated across
    /// <see cref="Extra"/> pixels, what's right of it moved right as much.
    /// </summary>
    struct MCStretch
    {
        int SliceLeft = 0;
        int SliceWidth = 0;
        int Extra = 0;
    };

    /// <summary>
    /// Port-only: a picture <paramref name="width"/> x <paramref name="height"/> at (<paramref name="x"/>,
    /// <paramref name="y"/>), its rows <paramref name="top"/> to <paramref name="bottom"/> drawn wider at each of
    /// <paramref name="stretches"/> (left to right; one with no extra width leaves the picture whole there).
    /// </summary>
    void PictureStretched(int x, int y, int width, int height, std::string_view source, int top, int bottom,
                          std::span<const MCStretch> stretches) const;
    /// <summary>
    /// Port-only: a page's picture <paramref name="width"/> x <paramref name="height"/> at (0, 0) drawn
    /// <paramref name="extra"/> wider, band by band (<see cref="PictureWidened"/>); with no extra width, whole as 1998
    /// drew it.
    /// </summary>
    void PictureInBands(int width, int height, std::string_view source, int extra, std::span<const MCBand> bands,
                        MCRmlArt::MCRetailPage retail);
    /// <summary>
    /// Words in the 1998 chat's bytes, written as <paramref name="font"/>'s WriteString wrote them (its cells' top left),
    /// cut <paramref name="cutWidth"/> pixels right of their left (none: the screen's edge).
    /// </summary>
    void Text(int x, int y, const MCGuiFont& font, std::string_view bytes, int cutWidth = 0);
    /// <summary>The painter's (0, 0) on the screen.</summary>
    int Left() const { return _Left; }
    int Top() const { return _Top; }

    /// <summary>The logistics palette's (lsrupm05) entry <paramref name="index"/> as "#rrggbb" (a reserved one black).</summary>
    static std::string ColourOf(uint8_t index);
    /// <summary>
    /// The colour of the lettering in <paramref name="zone"/> of 1998 picture <paramref name="picture"/>, as the campaign
    /// has it (MCRmlArt::LetteringColour), as "#rrggbb"; retail's grey, <paramref name="retail"/>, for grey lettering.
    /// </summary>
    static std::string LetteringInk(std::string_view picture, MCRmlArt::MCZone zone, std::string_view retail);
    /// <summary>
    /// Release 12's darkening of its unit box (MCRmlArt::LogisticsFade), as its GPU drew it at every size: one
    /// translucent colour over the box, the table's fit over the palette (FitColorTable's): "#rrggbbaa".
    /// </summary>
    static const std::string& FadeOverColour();
    /// <summary>
    /// Port-only: <paramref name="table"/> (a palette entry each entry becomes) over the palette
    /// <paramref name="colourOf"/> gives (each entry's red, green and blue) as one translucent colour, "#rrggbbaa".
    /// </summary>
    static std::string OverColour(const std::function<std::array<uint8_t, 3>(int32_t)>& colourOf, MCColorTable table);

    /// <summary>A list of <see cref="MCDrawn"/> bound as <paramref name="name"/> (its fields named for the documents).</summary>
    static void Bind(MCRmlModel& model, const std::string& name, std::vector<MCDrawn>& drawn);
    /// <summary>
    /// <paramref name="drawn"/> made <paramref name="size"/> long with things that draw nothing, where it's shorter: a
    /// list shown never shrinks (RmlUi reads a removed row's values once more as its list shrinks, and warns of each).
    /// </summary>
    static void PadTo(std::vector<MCDrawn>& drawn, size_t size);
    /// <summary>
    /// Whether <paramref name="shown"/> (a list as shown: styled, padded) shows just what <paramref name="drawn"/> (as
    /// painted) draws: padding and styling it would make the same list again.
    /// </summary>
    static bool Shows(const std::vector<MCDrawn>& shown, const std::vector<MCDrawn>& drawn);
    /// <summary>
    /// The styles of each thing in <paramref name="drawn"/> made (<see cref="MCDrawn::BoxStyle"/>'s): taken from the
    /// one at its place in <paramref name="shown"/> (the list as shown) where that one is drawn alike, so a frame makes
    /// only what moved.
    /// </summary>
    static void Style(std::vector<MCDrawn>& drawn, const std::vector<MCDrawn>& shown);
    /// <summary>
    /// <paramref name="drawn"/> (as painted) padded and styled to take the place of <paramref name="shown"/>; false, left
    /// as it was, when it draws just what that one shows.
    /// </summary>
    static bool Finish(std::vector<MCDrawn>& drawn, const std::vector<MCDrawn>& shown);
    /// <summary>
    /// <paramref name="now"/> (as painted) put in the place of <paramref name="shown"/>, the list bound as
    /// <paramref name="name"/>, its views told, when it draws anything else (<see cref="Finish"/>); whether it did.
    /// </summary>
    static bool Keep(MCRmlModel& model, const std::string& name, std::vector<MCDrawn>& shown, std::vector<MCDrawn> now);

private:
    /// <summary>A box on the screen: its left, top, and the first column and row past it.</summary>
    struct MCBox
    {
        int Left = 0;
        int Top = 0;
        int Right = 0;
        int Bottom = 0;
    };

    /// <summary>The box <paramref name="width"/> x <paramref name="height"/> at (<paramref name="x"/>, <paramref name="y"/>) on the screen, cut by the clip.</summary>
    MCBox Cut(int x, int y, int width, int height) const;
    /// <summary>
    /// A thing drawn in the box <paramref name="width"/> x <paramref name="height"/> at (<paramref name="x"/>,
    /// <paramref name="y"/>), cut by the clip; none when nothing of it shows. Its picture or words are
    /// <paramref name="drawnWidth"/> x <paramref name="drawnHeight"/> from the same place (none for a fill).
    /// </summary>
    void Add(MCDrawn drawn, int x, int y, int width, int height, int drawnWidth = 0, int drawnHeight = 0);
    /// <summary>
    /// Port-only: whether <paramref name="drawn"/>'s box must cut its picture or words, <paramref name="drawnWidth"/> x
    /// <paramref name="drawnHeight"/> from (InX, InY): they reach past the box, or touch its right or bottom edge where
    /// the menus are drawn on whole pixels. The software renderer lands such an edge at half a pixel on the pixel past
    /// it, where a clip leaves that pixel out (platform/MCUiDraws' MCUiPlace, MCRmlRecorder::Covered), so only a clip
    /// keeps the pixels as they were; the GPU draws an edge where it lies, as a clip cuts.
    /// </summary>
    bool CutsContent(const MCDrawn& drawn, int drawnWidth, int drawnHeight) const;

    std::vector<MCDrawn>* _Drawn;
    int _Left = 0;
    int _Top = 0;
    std::optional<MCBox> _Clip;
    /// <summary>Port-only: whether the menus are drawn on whole window pixels (the software renderer's).</summary>
    bool _WholePixels = true;
    MCRmlGameFonts::MCPart _Part = MCRmlGameFonts::MCPart::Stage;
};
