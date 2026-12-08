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

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>
#include <SDL3/SDL_log.h>

#include <array>
#include <format>
#include <optional>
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

    /// <summary>1998's fonts' colours, by class (battle_words.rcss's); another font writes white.</summary>
    const char* InkOf(const MCGuiFont& font)
    {
        const std::array<std::pair<const std::shared_ptr<MCGuiFont>*, const char*>, 7> inks = {{
            {&WhiteFont, "white"},
            {&BlueFont, "blue"},
            {&GreenFont, "green"},
            {&RedFont, "red"},
            {&GreyFont, "grey"},
            {&DimFont, "grey"},
            {&YellowFont, "yellow"},
        }};

        for (const auto& [ink, cls] : inks)
        {
            if (ink->get() == &font)
            {
                return cls;
            }
        }

        return "white";
    }

    /// <summary>The palette's colour <paramref name="color"/> as the display shows it now, as <c>#rrggbb</c>.</summary>
    std::string PaletteColour(uint8_t color)
    {
        std::array<MCVfxRgb, 1> entry{};

        if (const std::shared_ptr<MCDisplay> display = MCInput::Display(); display != nullptr)
        {
            display->GetPalette(color, entry);
        }

        return std::format("#{:02x}{:02x}{:02x}", entry[0].R, entry[0].G, entry[0].B);
    }

    /// <summary>
    /// <paramref name="clip"/> and the word in it set to <paramref name="word"/>, where it differs from
    /// <paramref name="was"/> (none: all of it).
    /// </summary>
    void Set(Rml::Element& clip, const MCClassicWords::MCWord& word, const MCClassicWords::MCWord* was)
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
            differs(&MCClassicWords::MCWord::W, word.W))
        {
            letters.SetProperty(Rml::PropertyId::Left, Rml::Property(static_cast<float>(word.X), Rml::Unit::DP));
            letters.SetProperty(Rml::PropertyId::Top, Rml::Property(static_cast<float>(word.Y), Rml::Unit::DP));
            letters.SetProperty(Rml::PropertyId::Width, Rml::Property(static_cast<float>(word.W), Rml::Unit::DP));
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

    /// <summary>The typed line's caret (battle_words.rcss's), a line a letter high.</summary>
    constexpr const char* CaretRml = "<span class=\"caret\"></span>";

    /// <summary>1998's letters <paramref name="text"/> (its font's bytes) as RML.</summary>
    std::string RmlOf(std::string_view text)
    {
        return Rml::StringUtilities::EncodeRml(MCChatView::AsUtf8(text));
    }

    /// <summary>
    /// A word of RML <paramref name="rml"/> set at screen point (<paramref name="x"/>, <paramref name="y"/>) by
    /// <paramref name="nudge"/>, in its class <paramref name="ink"/> or the colour <paramref name="colour"/>.
    /// </summary>
    void Push(std::string rml, int32_t x, int32_t y, const MCNudge& nudge, std::string_view ink, std::string colour)
    {
        const MCBox clip = ClipNow();
        const int32_t left = x + nudge.X - clip.X;
        Caught().push_back(MCClassicWords::MCWord{
            .Cls = std::format("{} {}", nudge.Cls, ink),
            .Text = std::move(rml),
            .Colour = std::move(colour),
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

MCClassicWords::MCClassicWords()
{
    SetDocument(WordsDocument);
}

MCClassicWords::~MCClassicWords() = default;

auto MCClassicWords::Catching() -> bool
{
    return !Live().expired();
}

auto MCClassicWords::Take(const MCGuiFont& font, std::string_view text, int32_t x, int32_t y, MCLook look) -> bool
{
    return Add(text, x, y, NudgeOf(look), InkOf(font), {});
}

auto MCClassicWords::Take(uint8_t color, std::string_view text, int32_t x, int32_t y, MCLook look) -> bool
{
    return Catching() && Add(text, x, y, NudgeOf(look), "palette", PaletteColour(color));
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
        Caught().back().Text += std::format("<span class=\"{}\">{}</span>", InkOf(font), RmlOf(text));
    }

    return true;
}

auto MCClassicWords::TakeCaret(int32_t x, int32_t y, bool after) -> bool
{
    if (!Catching())
    {
        return false;
    }

    if (after && !Caught().empty())
    {
        Caught().back().Text += CaretRml;
    }
    else
    {
        Push(CaretRml, x, y, DataNudge, "white", {});
    }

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

    if (now == _Words || !document.has_value())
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
            Set(clip, now[at], at < _Words.size() ? &_Words[at] : nullptr);
        }
        else if (at < _Words.size())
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
