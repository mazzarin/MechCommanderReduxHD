#include "stdafx.h"
#include "ui/MCRmlClassic.h"

#include "sprite/MCHdArt.h"
#include "ui/MCRmlGameFonts.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

namespace
{
    /// <summary>The tag of CLASSIC's stage.</summary>
    constexpr const char* StageTag = "classic-stage";
    /// <summary>The tag of what a drag carries off it.</summary>
    constexpr const char* CarriedTag = "classic-carried";
    /// <summary>The stage's width in its own pixels, where it isn't 640 (a page filling a wide window).</summary>
    constexpr const char* StageWidthAttribute = "stage-width";

    /// <summary>
    /// How far right and down the stage lies on the window, in its pixels, where a stage pixel isn't a whole number of them:
    /// a stage's row can then start at the very middle of a window's pixel (rows 14 and 102 at 1080 lines), where a page's
    /// picture shows the row before and a picture laid over it from that row its own, so a line grew a pixel thicker where
    /// a wide page's piece starts. A hair on, that pixel is the row before's for both.
    /// </summary>
    constexpr float OffTheMiddle = 1.0f / 64.0f;
    /// <summary>How much larger than their place whole letters may be: a hair, so a view just short of a whole scale has
    /// it.</summary>
    constexpr float LettersMostOver = 1.02f;
    /// <summary>How much of their place's size whole letters must have (2 of 1080 lines' 2.25 is 0.89).</summary>
    constexpr float LettersLeastShare = 0.85f;
    /// <summary>The fewest window pixels a font pixel is drawn as.</summary>
    constexpr int32_t LettersLeastTimes = 2;
    /// <summary>The steps of a pixel a scale is taken to, so one worked out two ways (the words', their labels') is one.</summary>
    constexpr float ScaleSteps = 1024.0f;
    /// <summary>The scale from which letters are drawn as shapes, unless whole ones have this much of the size.</summary>
    constexpr float ShapesFromScale = 4.0f;
    constexpr float ShapesUnlessShare = 0.97f;

    /// <summary>
    /// CLASSIC's stage: a 640x480 box in the 1998 screens' pixels (its sheet places it at the window's corner), whose
    /// transform puts it over 0.7.3's view of the window, made again whenever the window's size changes.
    /// </summary>
    /// <summary>Whether HD art is on (Register's).</summary>
    std::function<bool()>& HdOn()
    {
        static std::function<bool()> hd;
        return hd;
    }

    class MCClassicStage final : public Rml::Element
    {
    public:
        explicit MCClassicStage(const Rml::String& tag) : Rml::Element(tag) {}

    protected:
        void OnUpdate() override
        {
            const Rml::Context* context = GetContext();

            if (context == nullptr)
            {
                return;
            }

            const Rml::Vector2i window = context->GetDimensions();
            const int stageWidth = std::max(GetAttribute<int>(StageWidthAttribute, MCRmlClassic::ScreenWidth), 1);
            const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.x, window.y, stageWidth);
            MCRmlClassic::FollowLettering(window, HdOn() && HdOn()());

            if (window == _Fitted && stageWidth == _FittedWidth)
            {
                return;
            }

            _Fitted = window;
            _FittedWidth = stageWidth;
            const float scaleX = static_cast<float>(view.Width) / static_cast<float>(stageWidth);
            const float scaleY = static_cast<float>(view.Height) / static_cast<float>(MCRmlClassic::ScreenHeight);
            const float off = scaleY == std::round(scaleY) ? 0.0f : OffTheMiddle;
            SetProperty("transform",
                        std::format("translate({}px, {}px) scale({}, {})", static_cast<float>(view.X) + off,
                                    static_cast<float>(view.Y) + off, scaleX, scaleY));
        }

    private:
        Rml::Vector2i _Fitted{-1, -1};
        int _FittedWidth = 0;
    };

    /// <summary>
    /// What a drag carries off CLASSIC's stage (<c>drag: clone</c>): RmlUi's copy hangs from the pointer, outside the
    /// stage, so it was drawn in the stage's own pixels, a fifth of its size at 2260 lines (the user's, 28 Dec: "the player
    /// name is smaller"). The copy takes the stage's scale about the pointer, so it lies over the row it was picked from.
    /// </summary>
    class MCClassicCarried final : public Rml::Element
    {
    public:
        explicit MCClassicCarried(const Rml::String& tag) : Rml::Element(tag) {}

    protected:
        void OnUpdate() override
        {
            // Only the copy is dragged by its style (Context::CreateDragClone).
            const Rml::Context* context = GetContext();

            if (context == nullptr || !IsPseudoClassSet("drag"))
            {
                return;
            }

            const Rml::Vector2i window = context->GetDimensions();

            if (window == _Fitted)
            {
                return;
            }

            _Fitted = window;
            const float scale = MCRmlClassic::PixelsAStagePixel(window, MCRmlClassic::FillingWidth(window.x, window.y));
            // RmlUi puts the copy where it was from the pointer, which is at its parent's corner.
            SetProperty("transform-origin",
                        std::format("{}px {}px", -PixelsOf(Rml::PropertyId::Left), -PixelsOf(Rml::PropertyId::Top)));
            SetProperty("transform", std::format("scale({})", scale));
        }

    private:
        float PixelsOf(Rml::PropertyId id)
        {
            const Rml::Property* property = GetProperty(id);
            return property != nullptr && property->unit == Rml::Unit::PX ? property->Get<float>() : 0.0f;
        }

        Rml::Vector2i _Fitted{-1, -1};
    };

    /// <summary>The elements' instancers, alive while RmlUi is (its Factory keeps a pointer to each).</summary>
    template <typename Element> Rml::ElementInstancerGeneric<Element>& InstancerOf()
    {
        static Rml::ElementInstancerGeneric<Element> instancer;
        return instancer;
    }
}

MCRmlClassic::MCView MCRmlClassic::ViewOf(int width, int height, int stageWidth)
{
    width = std::max(width, 1);
    height = std::max(height, 1);
    stageWidth = std::max(stageWidth, 1);
    MCView view;

    // As wide as the window's height allows (0.7.3's output: the shown view's whole pixels, the far side rounded down).
    if (static_cast<int64_t>(width) * ScreenHeight >= static_cast<int64_t>(height) * stageWidth)
    {
        view.Height = height;
        view.Width = static_cast<int>(static_cast<int64_t>(height) * stageWidth / ScreenHeight);
    }
    else
    {
        view.Width = width;
        view.Height = static_cast<int>(static_cast<int64_t>(width) * ScreenHeight / stageWidth);
    }

    view.X = (width - view.Width) / 2;
    view.Y = (height - view.Height) / 2;
    return view;
}

int MCRmlClassic::FillingWidth(int width, int height)
{
    return height > 0 ? std::max(ScreenWidth,
                                 static_cast<int>(static_cast<int64_t>(std::max(width, 1)) * ScreenHeight / height))
                      : ScreenWidth;
}

std::pair<int, int> MCRmlClassic::StagePoint(int width, int height, int x, int y, int stageWidth)
{
    const MCView view = ViewOf(width, height, stageWidth);
    const auto stage = [](int at, int from, int size, int screen)
    { return size > 0 ? static_cast<int>(std::floor(static_cast<double>(at - from) * screen / size)) : 0; };
    return {stage(x, view.X, view.Width, std::max(stageWidth, 1)), stage(y, view.Y, view.Height, ScreenHeight)};
}

float MCRmlClassic::PixelsAStagePixel(Rml::Vector2i window, int stageWidth)
{
    const MCView view = ViewOf(window.x, window.y, stageWidth);
    return static_cast<float>(std::max(view.Height, 1)) / static_cast<float>(ScreenHeight);
}

bool MCRmlClassic::DrawnSharp(const MCView& view, bool hd)
{
    return hd && view.Width > ScreenWidth && view.Height > ScreenHeight;
}

MCRmlGameFonts::MCLettering MCRmlClassic::LetteringOf(const MCView& view, bool hd)
{
    return DrawnSharp(view, hd) ? LetteringAt(static_cast<float>(view.Height) / static_cast<float>(ScreenHeight))
                                : MCRmlGameFonts::MCLettering{};
}

MCRmlGameFonts::MCLettering MCRmlClassic::LetteringAt(float scale)
{
    using MCWay = MCRmlGameFonts::MCLettering::MCWay;

    if (GSmoothFont != 0)
    {
        return {.Way = MCWay::Strokes};
    }

    scale = std::round(scale * ScaleSteps) / ScaleSteps;
    const auto times = static_cast<int32_t>(std::floor(scale * LettersMostOver));
    const float share = static_cast<float>(times) / scale;
    const bool asShapes = scale >= ShapesFromScale && share < ShapesUnlessShare;

    if (asShapes)
    {
        return {.Way = MCWay::Shapes, .Times = static_cast<int32_t>(std::lround(scale))};
    }

    if (times >= LettersLeastTimes && share >= LettersLeastShare)
    {
        return {.Way = MCWay::Whole, .Times = times, .Share = share};
    }

    return {.Way = MCWay::Strokes};
}

MCRmlClassic::MCPanePlace MCRmlClassic::PaneOf(int stageWidth, double most)
{
    using MCClassicTokens::Campaign::WidestPlainHeight;
    using MCClassicTokens::Campaign::WidestPlainWidth;
    using MCClassicTokens::Screen::PaneWidth;

    if (stageWidth <= FillingWidth(WidestPlainWidth, WidestPlainHeight))
    {
        return {.Left = MCClassicTokens::Screen::PaneLeft + stageWidth - ScreenWidth};
    }

    const double scale = std::min(static_cast<double>(stageWidth) * WidestPlainHeight /
                                      (static_cast<double>(WidestPlainWidth) * ScreenHeight),
                                  most);
    const int left = stageWidth - static_cast<int>(std::floor(PaneWidth * scale));
    return {.Left = left, .Scale = static_cast<double>(stageWidth - left) / PaneWidth};
}

void MCRmlClassic::FollowLettering(Rml::Vector2i window, bool hd)
{
    const MCView view = ViewOf(window.x, window.y);
    const MCRmlGameFonts::MCLettering stage = LetteringOf(view, hd);
    const double pane = PaneOf(FillingWidth(window.x, window.y)).Scale;
    MCRmlGameFonts::Refresh(stage, pane > 1.0 && DrawnSharp(view, hd)
                                       ? LetteringAt(PixelsAStagePixel(window, ScreenWidth) * static_cast<float>(pane))
                                       : stage);
    MCRmlGameFonts::SetStageScale(PixelsAStagePixel(window, FillingWidth(window.x, window.y)));
}

void MCRmlClassic::Register(std::function<bool()> hd)
{
    HdOn() = std::move(hd);
    Rml::Factory::RegisterElementInstancer(StageTag, &InstancerOf<MCClassicStage>());
    Rml::Factory::RegisterElementInstancer(CarriedTag, &InstancerOf<MCClassicCarried>());
}

void MCRmlClassic::AddTokens(std::unordered_map<std::string, std::string>& tokens)
{
    for (const MCClassicTokens::MCCssToken& token : MCClassicTokens::CssTokens)
    {
        const auto [at, added] = tokens.try_emplace(
            std::string(token.Name), token.Colour.empty() ? std::to_string(token.Number) : std::string(token.Colour));

        if (!added)
        {
            SDL_Log("Menus: CLASSIC's token %.*s is set twice (kept %s)", static_cast<int>(token.Name.size()),
                    token.Name.data(), at->second.c_str());
        }
    }
}
