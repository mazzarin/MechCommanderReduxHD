#include "stdafx.h"
#include "ui/MCRmlClassic.h"

#include "ui/MCRmlGameFonts.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

namespace
{
    /// <summary>The tag of CLASSIC's stage.</summary>
    constexpr const char* StageTag = "classic-stage";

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
            const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.x, window.y);
            MCRmlGameFonts::Refresh(MCRmlClassic::DrawnSharp(view, HdOn() && HdOn()()));

            if (window == _Fitted)
            {
                return;
            }

            _Fitted = window;
            const float scaleX = static_cast<float>(view.Width) / static_cast<float>(MCRmlClassic::ScreenWidth);
            const float scaleY = static_cast<float>(view.Height) / static_cast<float>(MCRmlClassic::ScreenHeight);
            SetProperty("transform",
                        std::format("translate({}px, {}px) scale({}, {})", view.X, view.Y, scaleX, scaleY));
        }

    private:
        Rml::Vector2i _Fitted{-1, -1};
    };

    /// <summary>The stage's instancer, alive while RmlUi is (its Factory keeps a pointer to it).</summary>
    Rml::ElementInstancerGeneric<MCClassicStage>& StageInstancer()
    {
        static Rml::ElementInstancerGeneric<MCClassicStage> instancer;
        return instancer;
    }
}

MCRmlClassic::MCView MCRmlClassic::ViewOf(int width, int height)
{
    width = std::max(width, 1);
    height = std::max(height, 1);
    MCView view;

    // As wide as the window's height allows (0.7.3's output: the shown view's whole pixels, the far side rounded down).
    if (static_cast<int64_t>(width) * ScreenHeight >= static_cast<int64_t>(height) * ScreenWidth)
    {
        view.Height = height;
        view.Width = static_cast<int>(static_cast<int64_t>(height) * ScreenWidth / ScreenHeight);
    }
    else
    {
        view.Width = width;
        view.Height = static_cast<int>(static_cast<int64_t>(width) * ScreenHeight / ScreenWidth);
    }

    view.X = (width - view.Width) / 2;
    view.Y = (height - view.Height) / 2;
    return view;
}

std::pair<int, int> MCRmlClassic::StagePoint(int width, int height, int x, int y)
{
    const MCView view = ViewOf(width, height);
    const auto stage = [](int at, int from, int size, int screen)
    { return size > 0 ? static_cast<int>(std::floor(static_cast<double>(at - from) * screen / size)) : 0; };
    return {stage(x, view.X, view.Width, ScreenWidth), stage(y, view.Y, view.Height, ScreenHeight)};
}

bool MCRmlClassic::DrawnSharp(const MCView& view, bool hd)
{
    return hd && view.Width > ScreenWidth && view.Height > ScreenHeight;
}

void MCRmlClassic::Register(std::function<bool()> hd)
{
    HdOn() = std::move(hd);
    Rml::Factory::RegisterElementInstancer(StageTag, &StageInstancer());
}
