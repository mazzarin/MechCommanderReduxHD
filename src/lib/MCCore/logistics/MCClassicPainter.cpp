#include "stdafx.h"
#include "logistics/MCClassicPainter.h"
#include "color/MCPalette.h"
#include "gui/MCGuiFont.h"
#include "logistics/MCChatView.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "platform/MCSoftwareRenderer.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlModel.h"

#include <algorithm>
#include <cmath>

namespace
{
    /// <summary>The logistics screens' palette, whose entries release 12's lines and fills name.</summary>
    constexpr std::string_view LogisticsPalette = "logart/lsrupm05";
    constexpr size_t PaletteSize = 256;
    constexpr double ByteMax = 255.0;
    /// <summary>
    /// Port-only: the style of a box, picture or words not drawn (padding's box, a fill's picture and words): hidden, and
    /// alike in every row and frame, so RmlUi finds it unchanged and neither parses it again nor lays it out (a page
    /// switch rewrote hundreds of hidden parts' whole styles, perf-092). A box or picture shown again names every property
    /// it sets, display first.
    /// </summary>
    constexpr std::string_view HiddenStyle = "display:none";
    /// <summary>Words not drawn: hidden, in a family that is always there.</summary>
    constexpr std::string_view HiddenWords = "display:none;font-family:mc-white";
    /// <summary>
    /// Port-only: a box that cuts what's drawn in it (<see cref="MCDrawn::Clips"/>), and one that doesn't, in its own
    /// style: a class bound for it would be another view in each of thousands of rows, each read whenever its list
    /// changes. Always: RmlUi clips only what it counts as overflowing, which leaves out the placed picture and words.
    /// </summary>
    constexpr std::string_view ClipStyle = "overflow:hidden;clip:always";
    constexpr std::string_view UnclippedStyle = "overflow:visible;clip:auto";
    /// <summary>Port-only: characters RmlUi lays out other than as a glyph on the line (it breaks or spaces at them).</summary>
    constexpr std::string_view LaidOutApart = "\t\n\r";
    /// <summary>Port-only: a width wider than any box (<see cref="MCPainter::Uncut"/> is the widest).</summary>
    constexpr int PastAnyBox = MCPainter::Uncut + 1;

    /// <summary>Whether the styles (<see cref="MCPainter::Style"/>) of two things are alike: every value they're made from.</summary>
    bool StyledAlike(const MCDrawn& a, const MCDrawn& b)
    {
        return a.Kind == b.Kind && a.X == b.X && a.Y == b.Y && a.CutWidth == b.CutWidth && a.CutHeight == b.CutHeight &&
               a.InX == b.InX && a.InY == b.InY && a.Width == b.Width && a.Height == b.Height && a.Colour == b.Colour &&
               a.Family == b.Family && a.Clips == b.Clips;
    }

    /// <summary>Port-only: whether the menus are drawn on whole window pixels: the software renderer's (and none yet).</summary>
    bool MenusOnWholePixels()
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        return display == nullptr || display->RendererKind() == MCRendererKind::Software;
    }

    /// <summary>How wide <paramref name="font"/> draws <paramref name="utf8"/>: its glyphs' widths, as the menus draw them.</summary>
    int WordsWidth(const MCGuiFont& font, std::string_view utf8)
    {
        if (font.FontData.Empty())
        {
            return 0;
        }

        int width = 0;

        for (const uint8_t character : MCRmlGameFonts::Characters(utf8))
        {
            width += VfxCharacterWidth(font.FontData.Bytes(), character);
        }

        return width;
    }

    /// <summary>The palette's entries as read (black for every entry if it can't be read, and for the reserved ones).</summary>
    const std::array<SDL_Color, PaletteSize>& PaletteColours()
    {
        static const std::array<SDL_Color, PaletteSize> colours = []
        {
            std::array<SDL_Color, PaletteSize> read{};
            read.fill(SDL_Color{0, 0, 0, SDL_ALPHA_OPAQUE});
            const std::expected<std::array<SDL_Color, PaletteSize>, std::string> palette =
                MCRmlArt::Colors(LogisticsPalette);

            if (!palette.has_value())
            {
                SDL_Log("CLASSIC: the logistics palette (%.*s) can't be read: %s",
                        static_cast<int>(LogisticsPalette.size()), LogisticsPalette.data(), palette.error().c_str());
                return read;
            }

            for (size_t at = 0; at < PaletteSize; ++at)
            {
                if (!MCRmlArt::Reserved(static_cast<uint8_t>(at)))
                {
                    read[at] = (*palette)[at];
                }
            }

            return read;
        }();
        return colours;
    }

    /// <summary>The palette's entries as "#rrggbb".</summary>
    const std::array<std::string, PaletteSize>& Colours()
    {
        static const std::array<std::string, PaletteSize> colours = []
        {
            std::array<std::string, PaletteSize> named;

            for (size_t at = 0; at < PaletteSize; ++at)
            {
                const SDL_Color& colour = PaletteColours()[at];
                named[at] = std::format("#{:02x}{:02x}{:02x}", colour.r, colour.g, colour.b);
            }

            return named;
        }();
        return colours;
    }
}

MCPainter::MCPainter(std::vector<MCDrawn>& drawn, int left, int top, MCEdges edges)
    : _Drawn(&drawn)
    , _Left(left)
    , _Top(top)
    , _WholePixels(edges == MCEdges::Shown ? MenusOnWholePixels() : edges == MCEdges::WholePixels)
{
}

MCPainter MCPainter::At(int left, int top) const
{
    MCPainter at = *this;
    at._Left += left;
    at._Top += top;
    return at;
}

MCPainter MCPainter::Clipped(int x, int y, int width, int height) const
{
    MCPainter clipped = *this;
    clipped._Clip = Cut(x, y, width, height);
    return clipped;
}

MCPainter MCPainter::OnPane() const
{
    MCPainter pane = *this;
    pane._Part = MCRmlGameFonts::MCPart::Pane;
    return pane;
}

MCPainter::MCBox MCPainter::Cut(int x, int y, int width, int height) const
{
    const MCBox box{_Left + x, _Top + y, _Left + x + width, _Top + y + height};
    return _Clip.has_value() ? MCBox{std::max(box.Left, _Clip->Left), std::max(box.Top, _Clip->Top),
                                     std::min(box.Right, _Clip->Right), std::min(box.Bottom, _Clip->Bottom)}
                             : box;
}

void MCPainter::Add(MCDrawn drawn, int x, int y, int width, int height, int drawnWidth, int drawnHeight)
{
    const MCBox box = Cut(x, y, width, height);

    if (box.Right <= box.Left || box.Bottom <= box.Top)
    {
        return;
    }

    drawn.InX = _Left + x - box.Left;
    drawn.InY = _Top + y - box.Top;
    drawn.X = box.Left;
    drawn.Y = box.Top;
    drawn.CutWidth = box.Right - box.Left;
    drawn.CutHeight = box.Bottom - box.Top;
    drawn.Clips = CutsContent(drawn, drawnWidth, drawnHeight);
    _Drawn->push_back(std::move(drawn));
}

bool MCPainter::CutsContent(const MCDrawn& drawn, int drawnWidth, int drawnHeight) const
{
    // A fill draws only its box's ground, which its own clip never cuts.
    if (drawnWidth <= 0 || drawnHeight <= 0)
    {
        return false;
    }

    const int right = drawn.InX + drawnWidth;
    const int bottom = drawn.InY + drawnHeight;
    const bool past = drawn.InX < 0 || drawn.InY < 0 || right > drawn.CutWidth || bottom > drawn.CutHeight;
    const bool touches = right == drawn.CutWidth || bottom == drawn.CutHeight;
    return past || (touches && _WholePixels);
}

void MCPainter::Fill(int x, int y, int width, int height, uint8_t colour)
{
    Fill(x, y, width, height, ColourOf(colour));
}

void MCPainter::Fill(int x, int y, int width, int height, std::string colour)
{
    if (width <= 0 || height <= 0)
    {
        return;
    }

    Add(MCDrawn{.Kind = FillKind, .Width = width, .Height = height, .Colour = std::move(colour)}, x, y, width, height);
}

void MCPainter::Shade(int x, int y, int width, int height)
{
    Fill(x, y, width, height, FadeOverColour());
}

void MCPainter::Line(int x0, int y0, int x1, int y1, uint8_t colour)
{
    if (x0 == x1 || y0 == y1)
    {
        Fill(std::min(x0, x1), std::min(y0, y1), std::abs(x1 - x0) + 1, std::abs(y1 - y0) + 1, colour);
        return;
    }

    // A slanted line's pixels as VfxLineDraw steps them (unclipped): a pixel each along its longer way, the other way
    // stepped as the 0.32 fraction carries, from a half.
    constexpr uint32_t Half = 0x80000000u;
    constexpr int FractionBits = 32;
    const int across = std::abs(x1 - x0);
    const int down = std::abs(y1 - y0);
    const int stepX = x1 < x0 ? -1 : 1;
    const int stepY = y1 < y0 ? -1 : 1;
    MCLineCommand command{.X = x0, .Y = y0, .Color = colour};

    if (across == down)
    {
        command.Count = across + 1;
        command.MajorX = stepX;
        command.MajorY = stepY;
    }
    else if (across > down)
    {
        command.Count = across + 1;
        command.MajorX = stepX;
        command.MinorY = stepY;
        command.Slope = static_cast<uint32_t>((static_cast<uint64_t>(down) << FractionBits) / across);
        command.Fraction = Half;
    }
    else
    {
        command.Count = down + 1;
        command.MajorY = stepY;
        command.MinorX = stepX;
        command.Slope = static_cast<uint32_t>((static_cast<uint64_t>(across) << FractionBits) / down);
        command.Fraction = Half;
    }

    MCLinePixels(command, [this, colour](int32_t x, int32_t y) { Pixel(x, y, colour); });
}

void MCPainter::Pixel(int x, int y, uint8_t colour)
{
    Fill(x, y, 1, 1, colour);
}

void MCPainter::Picture(int x, int y, int width, int height, std::string_view source, int cutWidth, int cutHeight)
{
    if (source.empty())
    {
        return;
    }

    Add(MCDrawn{.Kind = PictureKind,
                .Width = width,
                .Height = height,
                .Colour = std::string(NoColour),
                .Source = std::string(source)},
        x, y, cutWidth > 0 ? cutWidth : width, cutHeight > 0 ? cutHeight : height, width, height);
}

void MCPainter::PictureTinted(int x, int y, int width, int height, std::string_view source, std::string tint)
{
    Add(MCDrawn{.Kind = PictureKind,
                .Width = width,
                .Height = height,
                .Colour = std::string(NoColour),
                .Source = std::string(source),
                .Tint = std::move(tint)},
        x, y, width, height, width, height);
}

void MCPainter::PictureWidened(int x, int y, int width, int height, std::string_view source, int extra,
                               const MCBand& band, MCRmlArt::MCRetailPage retail) const
{
    if (!band.Piece.empty() && extra > 0)
    {
        PicturePieced(x, y, width, height, source, extra, band, retail);
        return;
    }

    const MCStretch stretch{.SliceLeft = band.SliceLeft, .SliceWidth = band.SliceWidth, .Extra = extra};
    PictureStretched(x, y, width, height, source, band.Top, band.Bottom, {&stretch, 1});
}

int MCPainter::PieceWidth(const MCBand& band)
{
    return band.Through - band.PieceLeft.value_or(band.SliceLeft) + PieceExtra;
}

void MCPainter::PicturePieced(int x, int y, int width, int height, std::string_view source, int extra,
                              const MCBand& band, MCRmlArt::MCRetailPage retail) const
{
    // Port-only (the user's, 13 Dec): the band as without HD, its slice repeated, under the piece: a fan campaign's
    // page with no piece of its own shows its own picture there, never 1998's grey (the app's piece is cut from it).
    const MCStretch stretch{.SliceLeft = band.SliceLeft, .SliceWidth = band.SliceWidth, .Extra = extra};
    PictureStretched(x, y, width, height, source, band.Top, band.Bottom, {&stretch, 1});
    WidePiece(x, y, source, extra, band, retail);
}

std::string MCPainter::EndPiece(std::string_view piece)
{
    const size_t ending = piece.rfind('.');
    return ending == std::string_view::npos
               ? std::string()
               : std::format("{}{}{}", piece.substr(0, ending), EndMark, piece.substr(ending));
}

void MCPainter::WidePiece(int x, int y, std::string_view source, int extra, const MCBand& band,
                          MCRmlArt::MCRetailPage retail) const
{
    if (extra <= 0)
    {
        return;
    }

    // The piece from its left to the end of the slice's stretch moved by the extra width (again past its width), its
    // first pixels fading in over the slice unless it starts at a header's bar's left end.
    const int rows = band.Bottom - band.Top;
    const int left = band.PieceLeft.value_or(band.SliceLeft);
    const int feather = band.PieceLeft.has_value() ? 0 : PieceFeather;
    const int pieceWidth = PieceWidth(band);
    const int end = band.Through + extra;
    const int key = band.Key.value_or(band.Top);
    MCRmlArt::MCWide wide{.Top = key,
                          .Width = pieceWidth,
                          .Height = rows,
                          .Retail = retail,
                          .AppPiece = std::string(band.Piece),
                          .Page = std::string(source)};

    // The piece's columns from one to another. Past its width (a stage wider than 32:9), the piece again, fading in over
    // its own end or butting on it.
    const auto lay = [&](int from, int to)
    {
        const std::string piece = MCRmlArt::WideSource(wide);

        for (int at = left; at < to; at += pieceWidth - feather)
        {
            const int first = std::max(at, from);
            const int last = std::min(at + pieceWidth, to);

            if (first < last)
            {
                Clipped(x + first, y + band.Top, last - first, rows)
                    .Picture(x + at, y + band.Top, pieceWidth, rows, piece);
            }
        }
    };

    lay(left, end);

    // Where the page goes on, its own last columns coming in over the piece: a fan campaign's end piece, or the app's of
    // 1998's pixels or an earlier pack's, else none.
    const std::string ending = MCRmlArt::WideSource(MCRmlArt::MCWide{.Top = EndKey(key),
                                                                     .Width = EndFeather,
                                                                     .Height = rows,
                                                                     .Retail = retail,
                                                                     .AppPiece = EndPiece(band.Piece),
                                                                     .Page = std::string(source)});
    Clipped(x + end - EndFeather, y + band.Top, EndFeather, rows)
        .Picture(x + end - EndFeather, y + band.Top, EndFeather, rows, ending);

    // Today's HD page: the same metal on to the frame.
    if (band.Frame > band.Through)
    {
        wide.TodaysHdAlone = true;
        lay(end, band.Frame + extra);
    }
}

void MCPainter::PictureStretched(int x, int y, int width, int height, std::string_view source, int top, int bottom,
                                 std::span<const MCStretch> stretches) const
{
    // Each piece of the picture between the slices where it stands, the pieces right of a slice moved by its width.
    const int rows = bottom - top;
    int from = 0;
    int shift = 0;

    for (const MCStretch& stretch : stretches)
    {
        if (stretch.Extra <= 0 || stretch.SliceWidth <= 0)
        {
            continue;
        }

        Clipped(x + from + shift, y + top, stretch.SliceLeft - from, rows).Picture(x + shift, y, width, height, source);

        for (int at = 0; at < stretch.Extra; at += stretch.SliceWidth)
        {
            Clipped(x + stretch.SliceLeft + shift + at, y + top, std::min(stretch.SliceWidth, stretch.Extra - at), rows)
                .Picture(x + shift + at, y, width, height, source);
        }

        from = stretch.SliceLeft;
        shift += stretch.Extra;
    }

    Clipped(x + from + shift, y + top, width - from, rows).Picture(x + shift, y, width, height, source);
}

void MCPainter::PictureInBands(int width, int height, std::string_view source, int extra, std::span<const MCBand> bands,
                               MCRmlArt::MCRetailPage retail)
{
    if (extra <= 0)
    {
        Picture(0, 0, width, height, source);
        return;
    }

    for (const MCBand& band : bands)
    {
        PictureWidened(0, 0, width, height, source, extra, band, retail);
    }
}

void MCPainter::Text(int x, int y, const MCGuiFont& font, std::string_view bytes, int cutWidth)
{
    if (bytes.empty())
    {
        return;
    }

    std::string words = MCChatView::AsUtf8(bytes);
    // Port-only: words RmlUi would break or space other than by their glyphs (white-space: pre) count as reaching past
    // any box, so they stay clipped.
    const bool oneLine = words.find_first_of(LaidOutApart) == std::string::npos;
    // Letters a hair larger than their place (MCLettering::Share) reach as far as they're drawn.
    const int width = oneLine ? WordsWidth(font, words) : PastAnyBox;
    const int wordsWidth = oneLine ? std::max(width, MCRmlGameFonts::WidthShown(width, _Part)) : width;
    Add(MCDrawn{.Kind = TextKind,
                .Height = font.Height(),
                .Colour = std::string(NoColour),
                .Family = MCRmlGameFonts::FamilyOf(font, _Part),
                .Text = std::move(words)},
        x, y, cutWidth > 0 ? cutWidth : Uncut, font.Height(), wordsWidth, font.Height());
}

std::string MCPainter::ColourOf(uint8_t index)
{
    return Colours()[index];
}

std::string MCPainter::LetteringInk(std::string_view picture, MCRmlArt::MCZone zone, std::string_view retail)
{
    const std::optional<SDL_Color> lettering = MCRmlArt::LetteringColour(picture, zone);
    return lettering.has_value() ? std::format("#{:02x}{:02x}{:02x}", lettering->r, lettering->g, lettering->b)
                                 : std::string(retail);
}

const std::string& MCPainter::FadeOverColour()
{
    static const std::string colour = OverColour(
        [](int32_t index)
        {
            const SDL_Color& entry = PaletteColours()[static_cast<size_t>(index)];
            return std::array<uint8_t, 3>{entry.r, entry.g, entry.b};
        },
        MCRmlArt::LogisticsFade());
    return colour;
}

std::string MCPainter::OverColour(const std::function<std::array<uint8_t, 3>(int32_t)>& colourOf, MCColorTable table)
{
    const MCTableFit fit = FitColorTable(colourOf, table);
    // Drawn as C over the pixel with coverage 1 - k: its colour C / (1 - k) at that alpha, both in bytes (RmlUi's
    // colours: an rgba()'s alpha is a byte too).
    const int alpha = static_cast<int>(std::lround(std::clamp(1.0 - fit.Slope, 0.0, 1.0) * ByteMax));
    const auto channel = [alpha](double offset)
    { return alpha > 0 ? static_cast<int>(std::lround(std::clamp(offset * ByteMax / alpha, 0.0, 1.0) * ByteMax)) : 0; };

    return std::format("#{:02x}{:02x}{:02x}{:02x}", channel(fit.Offset[0]), channel(fit.Offset[1]),
                       channel(fit.Offset[2]), alpha);
}

void MCPainter::PadTo(std::vector<MCDrawn>& drawn, size_t size)
{
    if (drawn.size() < size)
    {
        drawn.resize(size, MCDrawn{.Kind = FillKind, .Colour = std::string(NoColour)});
    }
}

bool MCPainter::Shows(const std::vector<MCDrawn>& shown, const std::vector<MCDrawn>& drawn)
{
    if (drawn.size() > shown.size())
    {
        return false;
    }

    // What's past the things drawn is padding, all of it once its first is: a thing drawn always has a width (Add).
    if (drawn.size() < shown.size() && shown[drawn.size()].CutWidth != 0)
    {
        return false;
    }

    return std::ranges::equal(
        drawn, std::span(shown).first(drawn.size()), [](const MCDrawn& a, const MCDrawn& b)
        { return StyledAlike(a, b) && a.Source == b.Source && a.Tint == b.Tint && a.Text == b.Text; });
}

void MCPainter::Style(std::vector<MCDrawn>& drawn, const std::vector<MCDrawn>& shown)
{
    for (size_t at = 0; at < drawn.size(); ++at)
    {
        MCDrawn& thing = drawn[at];

        if (at < shown.size() && StyledAlike(thing, shown[at]))
        {
            thing.BoxStyle = shown[at].BoxStyle;
            thing.PictureStyle = shown[at].PictureStyle;
            thing.TextStyle = shown[at].TextStyle;
            continue;
        }

        // Each style shown names every property it sets, so a row's next style replaces the last whole. Padding (a thing
        // drawn always has a box, Add) and a picture or words not drawn are hidden.
        if (thing.CutWidth == 0 || thing.CutHeight == 0)
        {
            thing.BoxStyle = HiddenStyle;
            thing.PictureStyle = HiddenStyle;
            thing.TextStyle = HiddenWords;
            continue;
        }

        thing.BoxStyle = std::format("display:block;left:{}px;top:{}px;width:{}px;height:{}px;background-color:{};{}",
                                     thing.X, thing.Y, thing.CutWidth, thing.CutHeight, thing.Colour,
                                     thing.Clips ? ClipStyle : UnclippedStyle);
        thing.PictureStyle = thing.Kind == PictureKind
                                 ? std::format("display:block;left:{}px;top:{}px;width:{}px;height:{}px", thing.InX,
                                               thing.InY, thing.Width, thing.Height)
                                 : std::string(HiddenStyle);
        // Port-only: the words as wide as the box from their left, so RmlUi lays them out once, not first measuring how
        // wide they'd be (their lines are drawn from their left as before, never broken: white-space: pre).
        thing.TextStyle =
            thing.Kind == TextKind
                ? std::format(
                      "display:block;font-family:{};left:{}px;top:{}px;width:{}px;font-size:{}px;line-height:{}px",
                      thing.Family, thing.InX, thing.InY, thing.CutWidth - thing.InX, thing.Height, thing.Height)
                : std::string(HiddenWords);
    }
}

bool MCPainter::Finish(std::vector<MCDrawn>& drawn, const std::vector<MCDrawn>& shown)
{
    if (Shows(shown, drawn))
    {
        return false;
    }

    PadTo(drawn, shown.size());
    Style(drawn, shown);
    return true;
}

bool MCPainter::Keep(MCRmlModel& model, const std::string& name, std::vector<MCDrawn>& shown, std::vector<MCDrawn> now)
{
    if (!Finish(now, shown))
    {
        return false;
    }

    shown = std::move(now);
    model.Changed(name);
    return true;
}

void MCPainter::Bind(MCRmlModel& model, const std::string& name, std::vector<MCDrawn>& drawn)
{
    model.List(name, drawn, std::pair{"box", &MCDrawn::BoxStyle}, std::pair{"picture", &MCDrawn::PictureStyle},
               std::pair{"words", &MCDrawn::TextStyle}, std::pair{"source", &MCDrawn::Source},
               std::pair{"text", &MCDrawn::Text}, std::pair{"tint", &MCDrawn::Tint});
}
