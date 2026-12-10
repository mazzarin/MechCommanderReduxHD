#include "stdafx.h"
#include "iface/MCClassicWords.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiObject.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "platform/MCDisplay.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "ui/MCRmlGameFonts.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>
#include <SDL3/SDL_log.h>

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <tuple>
#include <utility>

namespace
{
    /// <summary>The words' document (battle_words.rml, under the app's ui folder).</summary>
    constexpr const char* WordsDocument = "battle_words.rml";
    /// <summary>The document's element holding the words' clips (the body holds the kit's focus ring too).</summary>
    constexpr const char* WordsHolder = "words";

    /// <summary>The screen up now, which 1998's words are handed to; none: 1998 writes them.</summary>
    std::weak_ptr<MCRmlScreen>& Live()
    {
        static std::weak_ptr<MCRmlScreen> live;
        return live;
    }

    /// <summary>Tests only: 1998's bitmap letters (MCClassicWords::SetBitmapLetters).</summary>
    bool& Bitmap()
    {
        static bool bitmap = false;
        return bitmap;
    }

    /// <summary>The words handed here since the layer last laid out.</summary>
    std::vector<MCClassicWords::MCWord>& Caught()
    {
        static std::vector<MCClassicWords::MCWord> caught;
        return caught;
    }

    /// <summary>A clip's box on the screen (MCClassicWords::MCClip).</summary>
    struct MCBox
    {
        int32_t X = 0;
        int32_t Y = 0;
        int32_t W = 0;
        int32_t H = 0;
    };

    /// <summary>The clip the words taken now show in; none: the screen.</summary>
    std::optional<MCBox>& Clip()
    {
        static std::optional<MCBox> clip;
        return clip;
    }

    /// <summary>
    /// A look's class (battle_words.rcss's) and its nudge from 1998's letters' top left to Saira's line box, in game
    /// pixels (the approved mock-up's, 7 Dec); a width, the box a word is centred in (none: as wide as it runs).
    /// </summary>
    struct MCNudge
    {
        const char* Cls;
        int X;
        int Y;
        int W;
    };

    constexpr MCNudge DataNudge{"word data", -1, -2, 0};
    constexpr MCNudge CallsignNudge{"word callsign", -3, -1, 0};
    constexpr MCNudge CountNudge{"word data centre", -1, -2, 11};
    constexpr MCNudge NumberNudge{"word number centre", 4, -6, 8};
    /// <summary>A range icon's cell: 1998's glyph's width.</summary>
    constexpr int IconWidth = 6;

    MCNudge NudgeOf(MCClassicWords::MCLook look)
    {
        switch (look)
        {
            case MCClassicWords::MCLook::Callsign:
                return CallsignNudge;
            case MCClassicWords::MCLook::Count:
                return CountNudge;
            case MCClassicWords::MCLook::Number:
                return NumberNudge;
            case MCClassicWords::MCLook::Data:
                break;
        }

        return DataNudge;
    }

    /// <summary>
    /// 1998's fonts' colours, by class (battle_words.rcss's), a row of the fonts' table (MCGuiSystem::LoadFonts: black,
    /// red, yellow, green, blue, grey, white, dim, the yellow and blue drop fonts) each, at every size.
    /// </summary>
    constexpr std::array<const char*, std::tuple_size_v<decltype(Fonts)>> InkOfRow = {
        "black", "red", "yellow", "green", "blue", "grey", "white", "grey", "yellow", "blue"};

    /// <summary>The fonts' table's row <paramref name="font"/> is in; none for a font not in it.</summary>
    std::optional<size_t> RowOf(const MCGuiFont& font)
    {
        for (size_t row = 0; row < Fonts.size(); row++)
        {
            if (std::ranges::any_of(Fonts[row], [&font](const auto& size) { return size.get() == &font; }))
            {
                return row;
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// The palette colour of each row's letters, as its font files draw them (the dim font's face; the drop fonts' under
    /// their black shadow): a scrolled page's lines in exactly 1998's colours.
    /// </summary>
    constexpr std::array<uint8_t, std::tuple_size_v<decltype(Fonts)>> LetterColourOfRow = {
        0x10, 0xef, 0xf2, 0xea, 0xe3, 0x15, 0x1f, 0xe6, 0xa1, 0xe3};

    /// <summary>
    /// A scrolled page's line's nudge from 1998's letters' top left to Saira's line box: 1998's glyphs leave their first
    /// column blank, so its letters start a pixel in; Saira's start there.
    /// </summary>
    constexpr MCNudge LineNudge{"word data", 1, -2, 0};
    /// <summary>1998's letters at 1998's places (MCOldLetters): no nudge, the font's own line.</summary>
    constexpr MCNudge OldNudge{"word old", 0, 0, 0};

    /// <summary>Whether an MCOldLetters lives.</summary>
    int& OldLettersLiving()
    {
        static int living = 0;
        return living;
    }

    bool OldLetters()
    {
        return OldLettersLiving() > 0;
    }

    /// <summary>1998's fonts' colours, by class (battle_words.rcss's); another font writes white.</summary>
    const char* InkOf(const MCGuiFont& font)
    {
        const std::optional<size_t> row = RowOf(font);
        return row.has_value() ? InkOfRow[*row] : "white";
    }

    /// <summary>
    /// A range icon of 1998's small fonts (their column of the fonts' table): its character, its colour (the palette's,
    /// the glyph's own), and whether it is the clan's cone (else the inner sphere's dot).
    /// </summary>
    struct MCIcon
    {
        char Glyph;
        uint8_t Colour;
        bool Clan;
    };

    constexpr std::array<MCIcon, 6> Icons = {{
        {'{', 0x0e, false},
        {'|', 0xe5, false},
        {'}', 0xee, false},
        {'\x1d', 0x0e, true},
        {'\x1e', 0xe5, true},
        {'\x1f', 0xee, true},
    }};

    /// <summary>The fonts' table's column of the small fonts, which draw the range icons.</summary>
    constexpr size_t SmallFonts = 0;

    /// <summary>The icon <paramref name="font"/> draws for <paramref name="c"/>; none for a letter.</summary>
    std::optional<MCIcon> IconOf(const MCGuiFont& font, char c)
    {
        const std::optional<size_t> row = RowOf(font);

        if (!row.has_value() || Fonts[*row][SmallFonts].get() != &font)
        {
            return std::nullopt;
        }

        const auto icon = std::ranges::find(Icons, c, &MCIcon::Glyph);
        return icon != Icons.end() ? std::optional<MCIcon>(*icon) : std::nullopt;
    }

    /// <summary>
    /// An icon's shape as RML (battle_words.rcss's), in the palette's colour <paramref name="colour"/>: 1998's 6x8 glyph,
    /// the inner sphere's dot (three, five, five, five and three pixels wide) or the clan's cone (one, one, three,
    /// three, five, five), each row a bar.
    /// </summary>
    std::string IconRml(const MCIcon& icon, std::string_view colour)
    {
        const std::string_view rows = icon.Clan ? "cone" : "dot";
        return std::format(
            "<div class=\"icon {}\"><div style=\"background-color: {}\"></div><div style=\"background-color: "
            "{}\"></div><div style=\"background-color: {}\"></div></div>",
            rows, colour, colour, colour);
    }

    /// <summary>
    /// <paramref name="clip"/> and the word in it set to <paramref name="word"/>, where it differs from
    /// <paramref name="was"/> (none: all of it), at the layer's unit <paramref name="unit"/>.
    /// </summary>
    void Set(Rml::Element& clip, const MCClassicWords::MCWord& word, const MCClassicWords::MCWord* was, float unit)
    {
        const auto differs = [was](auto member, const auto& now) { return was == nullptr || (*was).*member != now; };
        Rml::Element& letters = *clip.GetFirstChild();

        if (was == nullptr)
        {
            clip.RemoveProperty(Rml::PropertyId::Display);
        }

        if (differs(&MCClassicWords::MCWord::ClipX, word.ClipX) ||
            differs(&MCClassicWords::MCWord::ClipY, word.ClipY) ||
            differs(&MCClassicWords::MCWord::ClipW, word.ClipW) || differs(&MCClassicWords::MCWord::ClipH, word.ClipH))
        {
            clip.SetProperty(Rml::PropertyId::Left, Rml::Property(static_cast<float>(word.ClipX), Rml::Unit::DP));
            clip.SetProperty(Rml::PropertyId::Top, Rml::Property(static_cast<float>(word.ClipY), Rml::Unit::DP));
            clip.SetProperty(Rml::PropertyId::Width, Rml::Property(static_cast<float>(word.ClipW), Rml::Unit::DP));
            clip.SetProperty(Rml::PropertyId::Height, Rml::Property(static_cast<float>(word.ClipH), Rml::Unit::DP));
        }

        if (differs(&MCClassicWords::MCWord::Cls, word.Cls))
        {
            letters.SetAttribute("class", word.Cls);
        }

        if (differs(&MCClassicWords::MCWord::X, word.X) || differs(&MCClassicWords::MCWord::Y, word.Y) ||
            differs(&MCClassicWords::MCWord::W, word.W) || differs(&MCClassicWords::MCWord::Family, word.Family))
        {
            letters.SetProperty(Rml::PropertyId::Left, Rml::Property(static_cast<float>(word.X), Rml::Unit::DP));
            letters.SetProperty(Rml::PropertyId::Top, Rml::Property(static_cast<float>(word.Y), Rml::Unit::DP));

            // Port-only (the user's, 10 Dec: "the font is way too small"): 1998's letters are drawn a font pixel to a
            // pixel of the layer (MCRmlGameFonts: a bitmap font has one size), so the word is laid out in game pixels
            // and scaled by the layer's unit from its top left, as large as the 1998 picture under it.
            if (word.Family.empty())
            {
                letters.SetProperty(Rml::PropertyId::Width, Rml::Property(static_cast<float>(word.W), Rml::Unit::DP));
                letters.RemoveProperty(Rml::PropertyId::Transform);
                letters.RemoveProperty(Rml::PropertyId::TransformOriginX);
                letters.RemoveProperty(Rml::PropertyId::TransformOriginY);
            }
            else
            {
                letters.SetProperty(Rml::PropertyId::Width, Rml::Property(static_cast<float>(word.W), Rml::Unit::PX));
                letters.SetProperty("transform", std::format("scale({})", unit));
                letters.SetProperty("transform-origin", "0 0");
            }
        }

        if (differs(&MCClassicWords::MCWord::Colour, word.Colour))
        {
            if (word.Colour.empty())
            {
                letters.RemoveProperty(Rml::PropertyId::Color);
            }
            else
            {
                letters.SetProperty("color", word.Colour);
            }
        }

        if (differs(&MCClassicWords::MCWord::Family, word.Family))
        {
            if (word.Family.empty())
            {
                letters.RemoveProperty(Rml::PropertyId::FontFamily);
            }
            else
            {
                letters.SetProperty("font-family", word.Family);
            }
        }

        if (differs(&MCClassicWords::MCWord::Text, word.Text))
        {
            letters.SetInnerRML(word.Text);
        }
    }

    /// <summary>The screen's box: the clip's, or the whole screen.</summary>
    MCBox ClipNow()
    {
        if (Clip().has_value())
        {
            return *Clip();
        }

        const std::shared_ptr<MCGuiObject> screen = ScreenWindow();
        return MCBox{.W = screen != nullptr ? screen->Width() : 0, .H = screen != nullptr ? screen->Height() : 0};
    }

    /// <summary>The typed line's caret (battle_words.rcss's): a line its height high, in its word's box.</summary>
    std::string CaretRml(int32_t height)
    {
        return std::format("<div class=\"caret\" style=\"height: {}dp\"></div>", height);
    }

    /// <summary>1998's letters <paramref name="text"/> (its font's bytes) as RML.</summary>
    std::string RmlOf(std::string_view text)
    {
        return Rml::StringUtilities::EncodeRml(MCChatView::AsUtf8(text));
    }

    /// <summary>
    /// A word of RML <paramref name="rml"/> set at screen point (<paramref name="x"/>, <paramref name="y"/>) by
    /// <paramref name="nudge"/>, in its class <paramref name="ink"/> or the colour <paramref name="colour"/>.
    /// </summary>
    void Push(std::string rml, int32_t x, int32_t y, const MCNudge& nudge, std::string_view ink, std::string colour,
              std::string family = {})
    {
        const MCBox clip = ClipNow();
        const int32_t left = x + nudge.X - clip.X;
        Caught().push_back(MCClassicWords::MCWord{
            .Cls = std::format("{} {}", nudge.Cls, ink),
            .Text = std::move(rml),
            .Colour = std::move(colour),
            .Family = std::move(family),
            .X = left,
            .Y = y + nudge.Y - clip.Y,
            .W = nudge.W > 0 ? nudge.W : std::max(clip.W - left, 0),
            .ClipX = clip.X,
            .ClipY = clip.Y,
            .ClipW = clip.W,
            .ClipH = clip.H,
        });
    }

    /// <summary>
    /// A word set at screen point (<paramref name="x"/>, <paramref name="y"/>) by <paramref name="nudge"/>, in its class
    /// <paramref name="ink"/> or the colour <paramref name="colour"/>; whether it was taken.
    /// </summary>
    bool Add(std::string_view text, int32_t x, int32_t y, const MCNudge& nudge, std::string_view ink,
             std::string colour)
    {
        if (!MCClassicWords::Catching())
        {
            return false;
        }

        // 1998 wrote nothing for an empty word, nor does this; it is still the caller's not to write.
        if (!text.empty())
        {
            Push(RmlOf(text), x, y, nudge, ink, std::move(colour));
        }

        return true;
    }
}

MCClassicWords::MCClip::MCClip(int32_t x, int32_t y, int32_t width, int32_t height)
{
    Clip() = MCBox{.X = x, .Y = y, .W = width, .H = height};
}

MCClassicWords::MCClip::~MCClip()
{
    Clip().reset();
}

MCClassicWords::MCOldLetters::MCOldLetters()
{
    OldLettersLiving()++;
}

MCClassicWords::MCOldLetters::~MCOldLetters()
{
    OldLettersLiving()--;
}

MCClassicWords::MCClassicWords()
{
    SetDocument(WordsDocument);
}

MCClassicWords::~MCClassicWords() = default;

auto MCClassicWords::Catching() -> bool
{
    return !Live().expired();
}

auto MCClassicWords::PaletteColour(uint8_t color) -> std::string
{
    std::array<MCVfxRgb, 1> entry{};

    if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
    {
        display->GetPalette(color, entry);
    }

    return std::format("#{:02x}{:02x}{:02x}", entry[0].R, entry[0].G, entry[0].B);
}

auto MCClassicWords::Take(const MCGuiFont& font, std::string_view text, int32_t x, int32_t y, MCLook look) -> bool
{
    if (OldLetters())
    {
        if (Catching() && !text.empty())
        {
            Push(RmlOf(text), x, y, OldNudge, InkOf(font), {}, MCRmlGameFonts::FamilyOf(font));
        }

        return Catching();
    }

    return Add(text, x, y, NudgeOf(look), InkOf(font), {});
}

auto MCClassicWords::Take(uint8_t color, std::string_view text, int32_t x, int32_t y, MCLook look) -> bool
{
    return Catching() && Add(text, x, y, NudgeOf(look), "palette", PaletteColour(color));
}

auto MCClassicWords::TakeLine(const MCGuiFont& font, std::string_view text, int32_t x, int32_t y) -> bool
{
    if (!Catching())
    {
        return false;
    }

    // The icons and spaces a line starts with, each where 1998's glyphs put it; then its words from the next letter.
    size_t at = 0;

    for (; at < text.size(); at++)
    {
        const std::optional<MCIcon> icon = IconOf(font, text[at]);

        if (icon.has_value())
        {
            // The glyph's top left is its cell's, as 1998's letters' are: no nudge onto Saira's line.
            Push(IconRml(*icon, PaletteColour(icon->Colour)), x + font.Width(text.substr(0, at)), y,
                 MCNudge{"word", 0, 0, IconWidth}, "", {});
        }
        else if (text[at] != ' ')
        {
            break;
        }
    }

    const std::optional<size_t> row = RowOf(font);
    const int32_t left = x + font.Width(text.substr(0, at));

    if (row.has_value())
    {
        Add(text.substr(at), left, y, LineNudge, "palette", PaletteColour(LetterColourOfRow[*row]));
    }
    else
    {
        Add(text.substr(at), left, y, LineNudge, InkOf(font), {});
    }

    return true;
}

auto MCClassicWords::TakeCentred(const MCGuiFont& font, std::string_view text, int32_t left, int32_t width, int32_t y)
    -> bool
{
    return Add(text, left, y, MCNudge{"word data centre", 0, DataNudge.Y, width}, InkOf(font), {});
}

auto MCClassicWords::TakeCentred(uint8_t color, std::string_view text, int32_t left, int32_t width, int32_t y) -> bool
{
    return Catching() &&
           Add(text, left, y, MCNudge{"word data centre", 0, DataNudge.Y, width}, "palette", PaletteColour(color));
}

auto MCClassicWords::TakeAfter(const MCGuiFont& font, std::string_view text) -> bool
{
    if (!Catching() || Caught().empty())
    {
        return false;
    }

    if (!text.empty())
    {
        Caught().back().Text += OldLetters() ? std::format("<span style=\"font-family: {}\">{}</span>",
                                                           MCRmlGameFonts::FamilyOf(font), RmlOf(text))
                                             : std::format("<span class=\"{}\">{}</span>", InkOf(font), RmlOf(text));
    }

    return true;
}

auto MCClassicWords::TakeCaret(int32_t x, int32_t y, int32_t height) -> bool
{
    if (!Catching())
    {
        return false;
    }

    Push(CaretRml(height), x, y, MCNudge{"word", 0, 0, 1}, "white", {});
    return true;
}

auto MCClassicWords::SetBitmapLetters(bool bitmap) -> void
{
    Bitmap() = bitmap;
}

auto MCClassicWords::BitmapLetters() -> bool
{
    return Bitmap();
}

auto MCClassicWords::OnShow() -> void
{
    Live() = weak_from_this();
    Caught().clear();
}

auto MCClassicWords::OnHide() -> void
{
    Live().reset();
    Caught().clear();
}

auto MCClassicWords::BeforeLayout() -> void
{
    MCFrameLog::Scope part("logic.words");
    std::vector<MCWord> now = std::exchange(Caught(), {});
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return;
    }

    // A new unit (the window resized) sets every word again: 1998's letters are scaled by it (Set). The clips shown
    // before are still hidden past the new words.
    const Rml::Context* const context = document->get().GetContext();
    const float unit = context != nullptr ? context->GetDensityIndependentPixelRatio() : 1.0f;
    const size_t shown = _Words.size();

    if (unit != _Unit)
    {
        _Unit = unit;
        _Words.clear();
    }

    if (now == _Words)
    {
        return;
    }

    Rml::Element* const holder = document->get().GetElementById(WordsHolder);

    if (holder == nullptr)
    {
        SDL_Log("CLASSIC's words: %s has no #%s; %zu words not set", WordsDocument, WordsHolder, now.size());
        return;
    }

    // A clip with its word for each word, made as more are needed; those past the words hidden, kept for later.
    while (static_cast<size_t>(holder->GetNumChildren()) < now.size())
    {
        Rml::ElementPtr clip = document->get().CreateElement("div");
        clip->SetClass("clip", true);
        clip->AppendChild(document->get().CreateElement("div"));
        holder->AppendChild(std::move(clip));
    }

    for (int i = 0; i < holder->GetNumChildren(); i++)
    {
        Rml::Element& clip = *holder->GetChild(i);
        const auto at = static_cast<size_t>(i);

        if (at < now.size())
        {
            Set(clip, now[at], at < _Words.size() ? &_Words[at] : nullptr, _Unit);
        }
        else if (at < shown)
        {
            clip.SetProperty(Rml::PropertyId::Display, Rml::Property(Rml::Style::Display::None));
        }
    }

    _Words = std::move(now);
}

auto MCClassicWords::OnDestroy() -> void
{
    if (Live().lock().get() == this)
    {
        Live().reset();
    }

    Caught().clear();
    MCRmlScreen::OnDestroy();
}
