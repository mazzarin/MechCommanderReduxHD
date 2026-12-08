#include "stdafx.h"
#include "iface/MCClassicWords.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiObject.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "platform/MCFrameLog.h"
#include "ui/MCRmlModel.h"

#include <array>
#include <format>
#include <optional>
#include <utility>

namespace
{
    /// <summary>The words' document (battle_words.rml, under the app's ui folder).</summary>
    constexpr const char* WordsDocument = "battle_words.rml";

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

    /// <summary>The palette's colour <paramref name="color"/> now, as <c>#rrggbb</c> (its 6-bit parts widened).</summary>
    std::string PaletteColour(uint8_t color)
    {
        constexpr int SixBits = 6;
        constexpr int TopBits = 4;
        const auto wide = [](uint8_t part) { return (part << (8 - SixBits)) | (part >> TopBits); };
        const MCVfxRgb rgb = GuiSystem().CurrentPalette[color];
        return std::format("#{:02x}{:02x}{:02x}", wide(rgb.R), wide(rgb.G), wide(rgb.B));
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
        if (text.empty())
        {
            return true;
        }

        const MCBox clip = ClipNow();
        const int32_t left = x + nudge.X - clip.X;
        Caught().push_back(MCClassicWords::MCWord{
            .Cls = std::format("{} {}", nudge.Cls, ink),
            .Text = MCChatView::AsUtf8(text),
            .Colour = std::move(colour),
            .X = left,
            .Y = y + nudge.Y - clip.Y,
            .W = nudge.W > 0 ? nudge.W : std::max(clip.W - left, 0),
            .ClipX = clip.X,
            .ClipY = clip.Y,
            .ClipW = clip.W,
            .ClipH = clip.H,
        });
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

auto MCClassicWords::SetBitmapLetters(bool bitmap) -> void
{
    Bitmap() = bitmap;
}

auto MCClassicWords::BitmapLetters() -> bool
{
    return Bitmap();
}

auto MCClassicWords::MakeModels(Rml::Context& context) -> void
{
    _Model = std::make_unique<MCRmlModel>(context, "words");
    _Model->List("words", _Words, std::pair{"cls", &MCWord::Cls}, std::pair{"text", &MCWord::Text},
                 std::pair{"colour", &MCWord::Colour}, std::pair{"x", &MCWord::X}, std::pair{"y", &MCWord::Y},
                 std::pair{"w", &MCWord::W}, std::pair{"clipX", &MCWord::ClipX}, std::pair{"clipY", &MCWord::ClipY},
                 std::pair{"clipW", &MCWord::ClipW}, std::pair{"clipH", &MCWord::ClipH});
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

    if (now != _Words && _Model != nullptr)
    {
        _Words = std::move(now);
        _Model->Changed("words");
    }
}

auto MCClassicWords::OnDestroy() -> void
{
    if (Live().lock().get() == this)
    {
        Live().reset();
    }

    Caught().clear();
    _Model.reset();
    MCRmlScreen::OnDestroy();
}
