#include "stdafx.h"
#include "logistics/MCClassicLetters.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/FontMetrics.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace
{
    /// <summary>The face's capitals' height, as a share of its size.</summary>
    constexpr double CapitalsShare = 0.688;
    /// <summary>The narrowest a line is made to fit its room, against its own width.</summary>
    constexpr double Narrowest = 0.75;

    Rml::FontFaceHandle FaceOf(int size, int weight)
    {
        return Rml::GetFontEngineInterface()->GetFontFaceHandle(
            Rml::StringUtilities::ToLower(std::string(MCRmlMenus::FaceFamily)), Rml::Style::FontStyle::Normal,
            static_cast<Rml::Style::FontWeight>(weight), size);
    }
}

int MCClassicLetters::WidthOf(const std::string& utf8, int size, int weight)
{
    const Rml::FontFaceHandle face = FaceOf(size, weight);
    const Rml::String language;
    return face != 0 ? Rml::GetFontEngineInterface()->GetStringWidth(face, utf8, Rml::TextShapingContext{language}) : 0;
}

void MCClassicLetters::CutTo(std::string& utf8, double width, int size, int weight)
{
    while (!utf8.empty() && WidthOf(utf8, size, weight) > width)
    {
        const char* const last = Rml::StringUtilities::SeekBackwardUTF8(utf8.data() + utf8.size() - 1, utf8.data());
        utf8.erase(static_cast<size_t>(last - utf8.data()));
    }
}

MCClassicLetters::MCWords MCClassicLetters::Letter(std::string_view utf8, const MCFace& face, const MCRoom& room,
                                                   std::string_view ink, double pixels)
{
    // At the window's own size, then scaled into the stage: drawn as sharp as the menus' words.
    const int size = std::max(static_cast<int>(std::lround(face.Capitals * pixels / CapitalsShare)), 1);
    // Each row of theirs a row of the window's: only then are they sharp.
    const double scale = 1.0 / pixels;
    const double lean = face.Lean * face.Capitals;
    std::string text(utf8);
    double across = scale * face.Width;
    const double most = std::max(room.Width - lean, 0.0);

    if (const double wide = WidthOf(text, size, face.Weight) * across; wide > most)
    {
        across *= std::max(most / wide, Narrowest);
        CutTo(text, most / across, size, face.Weight);
    }

    const int width = WidthOf(text, size, face.Weight);
    // The baseline in a line as tall as the face's own.
    const Rml::FontFaceHandle handle = FaceOf(size, face.Weight);
    const Rml::FontMetrics metrics =
        handle != 0 ? Rml::GetFontEngineInterface()->GetFontMetrics(handle) : Rml::FontMetrics{};
    const double baseline = metrics.ascent * scale;
    const double spare = room.Align == MCAlign::Middle ? std::max(room.Width - lean - width * across, 0.0) / 2 : 0.0;

    const double top = std::round((room.Top + face.Capitals - baseline) * pixels) / pixels;
    // The letters lean about their box's top: their feet go left by the baseline's share.
    std::string shape = std::format("scale({:.5f},{:.5f})", across, scale);

    if (face.Lean != 0.0)
    {
        shape = std::format("skewX({:.4f}deg) {}", -std::atan(face.Lean) * 180.0 / std::numbers::pi, shape);
    }

    return {.Text = std::move(text),
            .Style = std::format("left:{:.3f}px;top:{:.3f}px;width:{}px;color:{};font-weight:{};font-size:{}px;"
                                 "line-height:{:.2f}px;transform:{}",
                                 room.Left + spare + face.Lean * baseline, top, width + 1, ink, face.Weight, size,
                                 metrics.ascent + metrics.descent, shape)};
}

void MCClassicLetters::Bind(MCRmlModel& model, const std::string& name, std::vector<MCWords>& words)
{
    model.List(name, words, std::pair{"text", &MCWords::Text}, std::pair{"style", &MCWords::Style});
}
