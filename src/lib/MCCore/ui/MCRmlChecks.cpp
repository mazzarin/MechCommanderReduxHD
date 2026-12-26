#include "stdafx.h"
#include "ui/MCRmlChecks.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/FontEngineInterface.h>

namespace
{
    /// <summary>How far a box may lie past an edge and still be within it (RmlUi's layout is floats).</summary>
    constexpr float Slack = 0.5f;
    /// <summary>
    /// How far past its box's width a wrapped line can run: RmlUi wraps to the width rounded up to a whole pixel
    /// (LineBox::AddBox), so it lies within a box that keeps a pixel of padding at its right.
    /// </summary>
    constexpr float WrapRounding = 1.0f;
    /// <summary>A background at least this opaque is the ground a text is read against (the well at 85%).</summary>
    constexpr uint8_t GroundAlpha = 217;
    /// <summary>A disabled thing's class: its words need only the large contrast.</summary>
    constexpr const char* OffClass = "off";
    /// <summary>A decorator that is a flat colour or a fade, not a picture, under text.</summary>
    constexpr const char* GroundOkClass = "ground-ok";
    /// <summary>A row its design cuts at its box's edge (a map description's banner row longer than the line).</summary>
    constexpr const char* CutClass = "cut";
    /// <summary>
    /// A placed element its design lays over words (a list's fade, a veil), the attribute's value saying why; any other
    /// placed element with a ground lying over a line of words hides it.
    /// </summary>
    constexpr const char* CoversAttribute = "data-covers";
    /// <summary>The kit's placed elements whose design lays them over words, each with why.</summary>
    struct MCCoverByDesign
    {
        const char* Class;
        const char* Why;
    };

    constexpr std::array<MCCoverByDesign, 3> CoversByDesign{{
        {"fade", "a scroll box's fade over its last lines: more lies below"},
        {"veil", "a window's veil dims the screen under it"},
        {"ring-over", "the chosen card's ring drawn round its name plate"},
    }};
    /// <summary>The kit's scrolling box: it hides what overflows it and scrolls to it (the wheel, the rail, the keys).</summary>
    constexpr const char* ScrollerClass = "scroller";
    constexpr float ByteMax = 255.0f;

    struct MCArea
    {
        float Left = 0.0f;
        float Top = 0.0f;
        float Right = 0.0f;
        float Bottom = 0.0f;

        bool Empty() const { return Right - Left <= Slack || Bottom - Top <= Slack; }
        bool Within(const MCArea& outer) const
        {
            return Left >= outer.Left - Slack && Top >= outer.Top - Slack && Right <= outer.Right + Slack &&
                   Bottom <= outer.Bottom + Slack;
        }

        bool Overlaps(const MCArea& other) const
        {
            return Left < other.Right - Slack && other.Left < Right - Slack && Top < other.Bottom - Slack &&
                   other.Top < Bottom - Slack;
        }

        MCArea Meet(const MCArea& other) const
        {
            return MCArea{std::max(Left, other.Left), std::max(Top, other.Top), std::min(Right, other.Right),
                          std::min(Bottom, other.Bottom)};
        }
    };

    MCArea AreaOf(Rml::Element& element, Rml::BoxArea box)
    {
        const Rml::Vector2f at = element.GetAbsoluteOffset(box);
        const Rml::Vector2f size = element.GetBox().GetSize(box);
        return MCArea{at.x, at.y, at.x + size.x, at.y + size.y};
    }

    /// <summary>An element as a selector names it: its tag, its classes, its id.</summary>
    std::string NameOf(Rml::Element& element)
    {
        std::string classes = element.GetClassNames();
        std::ranges::replace(classes, ' ', '.');
        const std::string id = element.GetId();
        return std::format("{}{}{}{}{}", element.GetTagName(), classes.empty() ? "" : ".", classes,
                           id.empty() ? "" : "#", id);
    }

    /// <summary>Whether <paramref name="element"/> clips what it holds (it scrolls or hides what overflows).</summary>
    bool Clips(Rml::Element& element)
    {
        const Rml::Style::ComputedValues& values = element.GetComputedValues();
        return values.overflow_x() != Rml::Style::Overflow::Visible ||
               values.overflow_y() != Rml::Style::Overflow::Visible;
    }

    /// <summary>Whether <paramref name="element"/> hides what overflows it (overflow hidden: it never scrolls to it).</summary>
    bool Hides(Rml::Element& element)
    {
        const Rml::Style::ComputedValues& values = element.GetComputedValues();
        return !element.IsClassSet(ScrollerClass) && (values.overflow_x() == Rml::Style::Overflow::Hidden ||
                                                      values.overflow_y() == Rml::Style::Overflow::Hidden);
    }

    /// <summary>Whether <paramref name="element"/>'s design lays it over words (data-covers, or the kit's own).</summary>
    bool CoversByDesignOf(Rml::Element& element)
    {
        return element.HasAttribute(CoversAttribute) ||
               std::ranges::any_of(CoversByDesign,
                                   [&](const MCCoverByDesign& cover) { return element.IsClassSet(cover.Class); });
    }

    /// <summary>Whether <paramref name="element"/> is a row cut at its edge by design (it clips its line).</summary>
    bool CutByDesign(Rml::Element& element)
    {
        return element.IsClassSet(CutClass) && Clips(element);
    }

    /// <summary>Whether <paramref name="element"/>'s words wrap to its box (its white-space breaks lines).</summary>
    bool Wraps(Rml::Element& element)
    {
        const Rml::Style::WhiteSpace space = element.GetComputedValues().white_space();
        return space == Rml::Style::WhiteSpace::Normal || space == Rml::Style::WhiteSpace::Prewrap ||
               space == Rml::Style::WhiteSpace::Preline;
    }

    /// <summary>Whether <paramref name="element"/> is placed out of the flow (an overlay, a fade, a ring).</summary>
    bool Placed(Rml::Element& element)
    {
        const Rml::Style::Position position = element.GetComputedValues().position();
        return position == Rml::Style::Position::Absolute || position == Rml::Style::Position::Fixed;
    }

    void CheckBoxes(Rml::Element& element, const MCArea& window, const MCArea& clip, std::string& wrong)
    {
        std::vector<std::pair<Rml::Element*, MCArea>> shown;
        const MCArea parent = AreaOf(element, Rml::BoxArea::Padding);
        const bool clipping = Clips(element);

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            Rml::Element& child = *element.GetChild(i);

            if (!child.IsVisible())
            {
                continue;
            }

            if (auto* text = dynamic_cast<Rml::ElementText*>(&child); text != nullptr)
            {
                if (CutByDesign(element))
                {
                    continue;
                }

                const MCArea content = AreaOf(element, Rml::BoxArea::Content);
                // A wrapped line may take the pixel RmlUi rounds its room up by, where the box keeps it as padding.
                const float right = Wraps(element) ? std::max(content.Right + Slack,
                                                              std::min(content.Right + WrapRounding, parent.Right))
                                                   : content.Right + Slack;
                const Rml::Vector2f origin = text->GetAbsoluteOffset(Rml::BoxArea::Border);
                const Rml::FontMetrics& face =
                    Rml::GetFontEngineInterface()->GetFontMetrics(element.GetFontFaceHandle());

                for (const Rml::ElementText::Line& line : text->GetLines())
                {
                    const MCArea letters{origin.x + line.position.x, origin.y + line.position.y - face.ascent,
                                         origin.x + line.position.x + static_cast<float>(line.width),
                                         origin.y + line.position.y + face.descent};

                    // Across its box: a line may run under a line box's leading, never past its sides.
                    if (letters.Left < content.Left - Slack || letters.Right > right)
                    {
                        wrong += std::format("'{}' spills from {} by {:.1f} px{}; ", line.text, NameOf(element),
                                             std::max(content.Left - letters.Left, letters.Right - content.Right),
                                             Wraps(element) ? "" : " (no wrap)");
                    }
                }

                continue;
            }

            const MCArea border = AreaOf(child, Rml::BoxArea::Border);
            // Siblings are compared inside their borders: two that share a border (a switch's halves) don't overlap.
            const MCArea inside = AreaOf(child, Rml::BoxArea::Padding);

            // Scrolled out of its clip: not shown.
            if (border.Meet(clip).Empty())
            {
                continue;
            }

            if (!border.Meet(clip).Within(window))
            {
                wrong += std::format("{} lies outside the window; ", NameOf(child));
            }

            if (!clipping && !Placed(child) && !border.Empty() && !border.Within(parent))
            {
                wrong += std::format("{} spills from {}; ", NameOf(child), NameOf(element));
            }

            if (!Placed(child))
            {
                for (const auto& [other, area] : shown)
                {
                    if (!inside.Empty() && !area.Empty() && inside.Overlaps(area))
                    {
                        wrong += std::format("{} overlaps {}; ", NameOf(child), NameOf(*other));
                    }
                }

                shown.emplace_back(&child, inside);
            }

            CheckBoxes(child, window, Clips(child) ? clip.Meet(AreaOf(child, Rml::BoxArea::Padding)) : clip, wrong);
        }
    }

    float Channel(uint8_t value)
    {
        constexpr float Knee = 0.03928f;
        constexpr float Linear = 12.92f;
        constexpr float Offset = 0.055f;
        constexpr float Gamma = 2.4f;
        const float c = static_cast<float>(value) / ByteMax;
        return c <= Knee ? c / Linear : std::pow((c + Offset) / (1.0f + Offset), Gamma);
    }

    /// <summary>WCAG's relative luminance.</summary>
    float Luminance(const Rml::Colourb& colour)
    {
        constexpr float Red = 0.2126f;
        constexpr float Green = 0.7152f;
        constexpr float Blue = 0.0722f;
        return Red * Channel(colour.red) + Green * Channel(colour.green) + Blue * Channel(colour.blue);
    }

    float ContrastOf(const Rml::Colourb& first, const Rml::Colourb& second)
    {
        constexpr float Flare = 0.05f;
        const float a = Luminance(first);
        const float b = Luminance(second);
        return (std::max(a, b) + Flare) / (std::min(a, b) + Flare);
    }

    /// <summary>A colour laid over black at its alpha.</summary>
    Rml::Colourb OverBlack(const Rml::Colourb& colour)
    {
        const auto mix = [&colour](uint8_t value)
        {
            return static_cast<uint8_t>(static_cast<int>(value) * static_cast<int>(colour.alpha) /
                                        static_cast<int>(ByteMax));
        };

        return Rml::Colourb(mix(colour.red), mix(colour.green), mix(colour.blue), static_cast<uint8_t>(ByteMax));
    }

    struct MCGround
    {
        Rml::Colourb Colour{0, 0, 0, static_cast<uint8_t>(ByteMax)};
        bool OnPicture = false;
        bool Disabled = false;
    };

    /// <summary>Whether <paramref name="element"/> or anything round it is off (a held switch's segment, its row).</summary>
    bool InsideOff(Rml::Element& element)
    {
        for (Rml::Element* at = &element; at != nullptr; at = at->GetParentNode())
        {
            if (at->IsClassSet(OffClass))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>What a text sits on: the nearest element out from it with a ground; a picture found first is a picture.</summary>
    MCGround GroundOf(Rml::Element& text)
    {
        MCGround ground;
        // Off anywhere round it, not only inside its ground (a held switch's segment is its own ground).
        ground.Disabled = text.GetParentNode() != nullptr && InsideOff(*text.GetParentNode());

        for (Rml::Element* element = text.GetParentNode(); element != nullptr; element = element->GetParentNode())
        {
            const Rml::Style::ComputedValues& values = element->GetComputedValues();

            if (values.background_color().alpha >= GroundAlpha)
            {
                ground.Colour = OverBlack(values.background_color());
                return ground;
            }

            if (values.has_decorator() && !element->IsClassSet(GroundOkClass))
            {
                ground.OnPicture = true;
                return ground;
            }
        }

        return ground;
    }

    void Walk(Rml::Element& element, float unit, const MCArea& window, MCArea clip,
              std::vector<MCRmlChecks::MCText>& found)
    {
        if (!element.IsVisible())
        {
            return;
        }

        if (Clips(element))
        {
            clip = clip.Meet(AreaOf(element, Rml::BoxArea::Padding));
        }

        if (auto* text = dynamic_cast<Rml::ElementText*>(&element); text != nullptr)
        {
            Rml::Element& parent = *text->GetParentNode();
            const MCArea box = AreaOf(parent, Rml::BoxArea::Border);
            const std::string words = text->GetText();

            if (words.find_first_not_of(" \t\r\n") != std::string::npos && !box.Meet(clip).Empty())
            {
                const Rml::Style::ComputedValues& values = parent.GetComputedValues();
                MCRmlChecks::MCText shown{.Words = words};
                // RmlUi sets the face at the font size cut to whole pixels.
                shown.Units = std::floor(values.font_size()) * MCRmlChecks::FaceBody / unit;
                const MCGround ground = GroundOf(*text);
                shown.Contrast = ContrastOf(values.color(), ground.Colour);
                shown.Need = ground.Disabled || shown.Units >= MCRmlChecks::LargeUnits ? MCRmlChecks::LargeContrast
                                                                                       : MCRmlChecks::TextContrast;
                shown.OnPicture = ground.OnPicture;
                shown.Inside = box.Meet(clip).Within(window);
                const Rml::Vector2f origin = text->GetAbsoluteOffset(Rml::BoxArea::Border);

                // A row cut at its edge by design is read as far as it shows.
                for (const Rml::ElementText::Line& line : text->GetLines())
                {
                    const float left = origin.x + line.position.x;

                    if (!CutByDesign(parent) &&
                        (left < clip.Left - Slack || left + static_cast<float>(line.width) > clip.Right + Slack))
                    {
                        shown.Whole = false;
                    }
                }

                found.push_back(std::move(shown));
            }
        }

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            Walk(*element.GetChild(i), unit, window, clip, found);
        }
    }

    /// <summary>The context's documents shown, in order.</summary>
    std::vector<std::reference_wrapper<Rml::ElementDocument>> ShownDocuments(Rml::Context& context)
    {
        std::vector<std::reference_wrapper<Rml::ElementDocument>> shown;

        for (int i = 0; i < context.GetNumDocuments(); ++i)
        {
            if (Rml::ElementDocument* document = context.GetDocument(i); document != nullptr && document->IsVisible())
            {
                shown.emplace_back(*document);
            }
        }

        return shown;
    }

    MCArea WindowOf(Rml::Context& context)
    {
        const Rml::Vector2i size = context.GetDimensions();
        return MCArea{0.0f, 0.0f, static_cast<float>(size.x), static_cast<float>(size.y)};
    }

    /// <summary>Saira Semi Condensed's capitals' height, of its size (its OS/2 table's sCapHeight: 688 of 1000).</summary>
    constexpr float CapHeight = 0.688f;
    /// <summary>A top bar: the page's first things lie <see cref="MCRmlChecks::PageTop"/> under its foot.</summary>
    constexpr const char* PageTopAttribute = "data-page-top";
    /// <summary>A box whose columns' first lines lie in line.</summary>
    constexpr const char* FirstLinesAttribute = "data-first-lines";
    /// <summary>A label naming what lies under it.</summary>
    constexpr const char* LabelAttribute = "data-label";
    /// <summary>The hint line's bar and its row.</summary>
    constexpr const char* HintBarId = "hintbar";
    constexpr const char* HintsClass = "hints";
    /// <summary>A label with nothing drawn this many units under it names nothing shown.</summary>
    constexpr float LabelReach = 32.0f;

    /// <summary>Something drawn: a line of words (its capitals' top to its baseline), a ground, a frame's side.</summary>
    struct MCMark
    {
        MCArea Area;
        /// <summary>The element drawing it: a line's element, a ground's or a frame's.</summary>
        Rml::Element* Owner = nullptr;
    };

    /// <summary>Whether <paramref name="element"/> is <paramref name="root"/> or lies inside it.</summary>
    bool InsideOf(Rml::Element* element, Rml::Element& root)
    {
        for (; element != nullptr; element = element->GetParentNode())
        {
            if (element == &root)
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>Whether two areas share some of their width.</summary>
    bool Across(const MCArea& one, const MCArea& other)
    {
        return one.Left < other.Right - Slack && other.Left < one.Right - Slack;
    }

    /// <summary>A text's lines of words, each from its capitals' top to its baseline.</summary>
    /// <summary>A line of words: its capitals' top to its baseline, and its words.</summary>
    struct MCWordsLine
    {
        MCArea Area;
        std::string Words;
    };

    /// <summary>The lines of words <paramref name="text"/> draws (blank ones left out), in order.</summary>
    std::vector<MCWordsLine> WordsLinesOf(Rml::ElementText& text)
    {
        std::vector<MCWordsLine> lines;
        // RmlUi sets the face at the font size cut to whole pixels.
        const float capitals = std::floor(text.GetParentNode()->GetComputedValues().font_size()) * CapHeight;
        const Rml::Vector2f origin = text.GetAbsoluteOffset(Rml::BoxArea::Border);

        for (const Rml::ElementText::Line& line : text.GetLines())
        {
            if (line.text.find_first_not_of(" \t\r\n") == std::string::npos)
            {
                continue;
            }

            const float left = origin.x + line.position.x;
            const float baseline = origin.y + line.position.y;
            lines.push_back(
                {MCArea{left, baseline - capitals, left + static_cast<float>(line.width), baseline}, line.text});
        }

        return lines;
    }

    std::vector<MCArea> LinesOf(Rml::ElementText& text)
    {
        std::vector<MCArea> lines;
        std::ranges::transform(WordsLinesOf(text), std::back_inserter(lines), &MCWordsLine::Area);
        return lines;
    }

    /// <summary>
    /// What <paramref name="element"/> and all it holds draw, as far as <paramref name="clip"/> shows it: its lines of
    /// words, its ground (a colour or a decorator), each side of its frame as a line of its own.
    /// </summary>
    void MarksOf(Rml::Element& element, const MCArea& clip, std::vector<MCMark>& found)
    {
        if (!element.IsVisible())
        {
            return;
        }

        const auto add = [&](const MCArea& area, Rml::Element* owner)
        {
            if (const MCArea shown = area.Meet(clip); !shown.Empty())
            {
                found.push_back(MCMark{shown, owner});
            }
        };

        if (auto* text = dynamic_cast<Rml::ElementText*>(&element); text != nullptr)
        {
            for (const MCArea& line : LinesOf(*text))
            {
                add(line, text->GetParentNode());
            }

            return;
        }

        const Rml::Style::ComputedValues& values = element.GetComputedValues();
        const MCArea border = AreaOf(element, Rml::BoxArea::Border);

        if (values.background_color().alpha > 0 || values.has_decorator())
        {
            add(border, &element);
        }

        if (values.border_top_width() > 0.0f && values.border_top_color().alpha > 0)
        {
            add(MCArea{border.Left, border.Top, border.Right, border.Top + values.border_top_width()}, &element);
        }

        if (values.border_bottom_width() > 0.0f && values.border_bottom_color().alpha > 0)
        {
            add(MCArea{border.Left, border.Bottom - values.border_bottom_width(), border.Right, border.Bottom},
                &element);
        }

        if (values.border_left_width() > 0.0f && values.border_left_color().alpha > 0)
        {
            add(MCArea{border.Left, border.Top, border.Left + values.border_left_width(), border.Bottom}, &element);
        }

        if (values.border_right_width() > 0.0f && values.border_right_color().alpha > 0)
        {
            add(MCArea{border.Right - values.border_right_width(), border.Top, border.Right, border.Bottom}, &element);
        }

        const MCArea inner = Clips(element) ? clip.Meet(AreaOf(element, Rml::BoxArea::Padding)) : clip;

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            MarksOf(*element.GetChild(i), inner, found);
        }
    }

    /// <summary>Every shown element in <paramref name="element"/> carrying <paramref name="attribute"/>.</summary>
    void Carrying(Rml::Element& element, const char* attribute, std::vector<Rml::Element*>& found)
    {
        if (!element.IsVisible())
        {
            return;
        }

        if (element.HasAttribute(attribute))
        {
            found.push_back(&element);
        }

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            Carrying(*element.GetChild(i), attribute, found);
        }
    }

    /// <summary>What shows round <paramref name="element"/>: the window as its clipping ancestors cut it.</summary>
    MCArea ClipOf(Rml::Element& element, const MCArea& window)
    {
        MCArea clip = window;

        for (Rml::Element* parent = element.GetParentNode(); parent != nullptr; parent = parent->GetParentNode())
        {
            if (Clips(*parent))
            {
                clip = clip.Meet(AreaOf(*parent, Rml::BoxArea::Padding));
            }
        }

        return clip;
    }

    /// <summary>Every line of words <paramref name="element"/> shows within <paramref name="clip"/>, in order.</summary>
    void LinesIn(Rml::Element& element, const MCArea& clip, std::vector<MCArea>& found)
    {
        if (!element.IsVisible())
        {
            return;
        }

        if (auto* text = dynamic_cast<Rml::ElementText*>(&element); text != nullptr)
        {
            std::ranges::copy_if(LinesOf(*text), std::back_inserter(found),
                                 [&](const MCArea& line) { return !line.Meet(clip).Empty(); });
            return;
        }

        const MCArea inner = Clips(element) ? clip.Meet(AreaOf(element, Rml::BoxArea::Padding)) : clip;

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            LinesIn(*element.GetChild(i), inner, found);
        }
    }

    /// <summary>The box that hides what overflows it nearest round a line, and what it shows.</summary>
    struct MCHider
    {
        Rml::Element* Box = nullptr;
        MCArea Shows;
    };

    /// <summary>
    /// The cut lines' problems: a line of words shown (not scrolled away) but not whole inside the boxes round it that
    /// hide what overflows them, top, foot or side (a summary's last line under a box's foot), but a row its design cuts
    /// (class <c>cut</c>). A scrolling box's edge cuts its lines by design (its fade).
    /// </summary>
    void CheckCuts(Rml::Element& element, const MCArea& scrolls, const MCHider& hider, std::string& wrong)
    {
        if (!element.IsVisible())
        {
            return;
        }

        if (auto* text = dynamic_cast<Rml::ElementText*>(&element); text != nullptr)
        {
            if (hider.Box == nullptr || CutByDesign(*text->GetParentNode()))
            {
                return;
            }

            for (const MCWordsLine& line : WordsLinesOf(*text))
            {
                if (!line.Area.Meet(scrolls).Empty() && !line.Area.Within(hider.Shows))
                {
                    wrong += std::format("'{}' is cut by {}; ", line.Words, NameOf(*hider.Box));
                }
            }

            return;
        }

        const MCArea padding = AreaOf(element, Rml::BoxArea::Padding);
        const MCArea inner = Clips(element) && !Hides(element) ? scrolls.Meet(padding) : scrolls;
        const MCHider within =
            Hides(element) ? MCHider{&element, hider.Box == nullptr ? padding : hider.Shows.Meet(padding)} : hider;

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            CheckCuts(*element.GetChild(i), inner, within, wrong);
        }
    }

    /// <summary>A line of words as shown, the element drawing it, and its place in the document's order.</summary>
    struct MCShownLine
    {
        MCArea Area;
        std::string Words;
        Rml::Element* Owner = nullptr;
        size_t Order = 0;
    };

    /// <summary>A placed element with a ground (a colour or a decorator), and its place in the document's order.</summary>
    struct MCCover
    {
        Rml::Element* Element = nullptr;
        size_t Order = 0;
    };

    /// <summary>The lines of words shown within <paramref name="clip"/>, and the placed elements with a ground.</summary>
    void GatherCovers(Rml::Element& element, const MCArea& clip, size_t& order, std::vector<MCShownLine>& lines,
                      std::vector<MCCover>& covers)
    {
        if (!element.IsVisible())
        {
            return;
        }

        const size_t at = order++;

        if (auto* text = dynamic_cast<Rml::ElementText*>(&element); text != nullptr)
        {
            for (const MCWordsLine& line : WordsLinesOf(*text))
            {
                if (const MCArea shown = line.Area.Meet(clip); !shown.Empty())
                {
                    lines.push_back({shown, line.Words, text->GetParentNode(), at});
                }
            }

            return;
        }

        const Rml::Style::ComputedValues& values = element.GetComputedValues();

        if (Placed(element) && !CoversByDesignOf(element) &&
            (values.background_color().alpha > 0 || values.has_decorator()))
        {
            covers.push_back({&element, at});
        }

        const MCArea inner = Clips(element) ? clip.Meet(AreaOf(element, Rml::BoxArea::Padding)) : clip;

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            GatherCovers(*element.GetChild(i), inner, order, lines, covers);
        }
    }

    /// <summary>
    /// The nearest positioned element round <paramref name="element"/> (placed, or relative: each drawn over the flow in
    /// the document's order), itself counted; none in the flow.
    /// </summary>
    Rml::Element* PositionedRound(Rml::Element* element)
    {
        for (Rml::Element* at = element; at != nullptr; at = at->GetParentNode())
        {
            if (Placed(*at) || at->GetComputedValues().position() == Rml::Style::Position::Relative)
            {
                return at;
            }
        }

        return nullptr;
    }

    /// <summary>
    /// The covers' problems: a placed element with a ground (a button laid over a page) lying over a line of words it
    /// doesn't hold and draws after (one in the flow, or in a placed element round it or before it), but one its design
    /// lays there (<see cref="CoversAttribute"/>).
    /// </summary>
    void CheckCovers(Rml::ElementDocument& document, const MCArea& window, std::string& wrong)
    {
        std::vector<MCShownLine> lines;
        std::vector<MCCover> covers;
        size_t order = 0;
        GatherCovers(document, window, order, lines, covers);

        for (const MCCover& cover : covers)
        {
            const MCArea area = AreaOf(*cover.Element, Rml::BoxArea::Border).Meet(ClipOf(*cover.Element, window));

            for (const MCShownLine& line : lines)
            {
                // Its own words; or words in a positioned element drawn after it, not one round it (over it).
                Rml::Element* placed = PositionedRound(line.Owner);
                const bool drawnOver =
                    placed != nullptr && line.Order > cover.Order && !InsideOf(cover.Element, *placed);

                if (!InsideOf(line.Owner, *cover.Element) && !drawnOver && area.Overlaps(line.Area))
                {
                    wrong += std::format("{} lies over '{}' in {}; ", NameOf(*cover.Element), line.Words,
                                         NameOf(*line.Owner));
                }
            }
        }
    }

    /// <summary>The page top's problems: the first thing under each marked bar not PageTop under its foot.</summary>
    void CheckPageTops(Rml::Element& document, const std::vector<MCMark>& marks, float unit, std::string& wrong)
    {
        std::vector<Rml::Element*> bars;
        Carrying(document, PageTopAttribute, bars);

        for (Rml::Element* bar : bars)
        {
            const MCArea area = AreaOf(*bar, Rml::BoxArea::Border);
            std::optional<float> first;

            for (const MCMark& mark : marks)
            {
                if (!InsideOf(mark.Owner, *bar) && mark.Area.Top >= area.Bottom - Slack && Across(mark.Area, area))
                {
                    first = std::min(first.value_or(mark.Area.Top), mark.Area.Top);
                }
            }

            if (const float gap = first ? (*first - area.Bottom) / unit : MCRmlChecks::PageTop;
                std::abs(gap - MCRmlChecks::PageTop) > MCRmlChecks::RhythmSlack)
            {
                wrong += std::format("the first thing under {} lies {:.2f} units under it, not {:g}; ", NameOf(*bar),
                                     gap, MCRmlChecks::PageTop);
            }
        }
    }

    /// <summary>The hint line's problems: a row of #hintbar's whose middle isn't HintMiddle over the window's foot.</summary>
    void CheckHintLine(Rml::ElementDocument& document, const MCArea& window, float unit, std::string& wrong)
    {
        Rml::Element* bar = document.GetElementById(HintBarId);

        if (bar == nullptr || !bar->IsVisible(true))
        {
            return;
        }

        Rml::ElementList rows;
        bar->GetElementsByClassName(rows, HintsClass);

        for (Rml::Element* row : rows)
        {
            if (!row->IsVisible(true))
            {
                continue;
            }

            const MCArea area = AreaOf(*row, Rml::BoxArea::Border);

            if (const float middle = (window.Bottom - (area.Top + area.Bottom) / 2.0f) / unit;
                std::abs(middle - MCRmlChecks::HintMiddle) > MCRmlChecks::RhythmSlack)
            {
                wrong += std::format("{}'s middle lies {:.2f} units over the window's foot, not {:g}; ", NameOf(*row),
                                     middle, MCRmlChecks::HintMiddle);
            }
        }
    }

    /// <summary>The first lines' problems: a marked box's columns' first lines' capitals not in line.</summary>
    void CheckFirstLines(Rml::Element& document, const MCArea& window, float unit, std::string& wrong)
    {
        std::vector<Rml::Element*> boxes;
        Carrying(document, FirstLinesAttribute, boxes);

        for (Rml::Element* box : boxes)
        {
            std::vector<float> tops;

            for (int i = 0; i < box->GetNumChildren(); ++i)
            {
                Rml::Element& column = *box->GetChild(i);
                std::vector<MCArea> lines;

                if (!Placed(column))
                {
                    LinesIn(column, ClipOf(column, window), lines);
                }

                if (!lines.empty())
                {
                    tops.push_back(lines.front().Top);
                }
            }

            if (tops.size() > 1)
            {
                const auto [low, high] = std::ranges::minmax(tops);

                if ((high - low) / unit > MCRmlChecks::RhythmSlack)
                {
                    wrong += std::format("{}'s columns' first lines lie {:.2f} units apart; ", NameOf(*box),
                                         (high - low) / unit);
                }
            }
        }
    }

    /// <summary>
    /// The labels' problems: a marked label shown nearer what's over it than its share of what it names. One with nothing
    /// drawn within <see cref="LabelReach"/> under it names nothing shown (an empty list, lines scrolled away).
    /// </summary>
    void CheckLabels(Rml::Element& document, const std::vector<MCMark>& marks, const MCArea& window, float unit,
                     std::string& wrong)
    {
        std::vector<Rml::Element*> labels;
        Carrying(document, LabelAttribute, labels);

        for (Rml::Element* label : labels)
        {
            std::vector<MCArea> lines;
            LinesIn(*label, ClipOf(*label, window), lines);

            if (lines.empty())
            {
                continue;
            }

            const float capitals = std::ranges::min(lines, {}, &MCArea::Top).Top;
            const float baseline = std::ranges::max(lines, {}, &MCArea::Bottom).Bottom;
            const MCArea area = AreaOf(*label, Rml::BoxArea::Border);
            std::optional<float> over;
            std::optional<float> under;

            for (const MCMark& mark : marks)
            {
                // Its own, beside it, or a ground or a side running past it.
                if (InsideOf(mark.Owner, *label) || !Across(mark.Area, area) ||
                    (mark.Area.Top < capitals && mark.Area.Bottom > baseline))
                {
                    continue;
                }

                if (mark.Area.Bottom <= capitals + Slack)
                {
                    over = std::max(over.value_or(mark.Area.Bottom), mark.Area.Bottom);
                }
                else if (mark.Area.Top >= baseline - Slack)
                {
                    under = std::min(under.value_or(mark.Area.Top), mark.Area.Top);
                }
            }

            if (over && under)
            {
                const float above = (capitals - *over) / unit;
                const float below = (*under - baseline) / unit;

                if (below <= LabelReach && below > MCRmlChecks::LabelShare * above + MCRmlChecks::RhythmSlack)
                {
                    wrong += std::format("{} lies {:.2f} units under what's over it and {:.2f} over what it names; ",
                                         NameOf(*label), above, below);
                }
            }
        }
    }

    /// <summary>CLASSIC's stage (ui/MCRmlClassic): 1998's screen in its own pixels, drawn over the window by a transform.</summary>
    constexpr const char* StageTag = "classic-stage";
    /// <summary>CLASSIC's words: one line in a game font, placed where 1998 wrote it (ui/classic/classic.rcss).</summary>
    constexpr const char* ClassicTextClass = "text";
    constexpr const char* PictureTag = "img";
    constexpr uint8_t OpaqueAlpha = 255;

    /// <summary>
    /// A CLASSIC screen's part (its drawn list), or the one picture of it named, whose design draws it over the page's
    /// words: 1998's, release 12's copied pixel for pixel (the CLASSIC menus' own diffs against it).
    /// </summary>
    struct MCClassicCover
    {
        std::string_view Part;
        /// <summary>The picture's source; empty for the whole part.</summary>
        std::string_view Picture;
        std::string_view Why;
    };

    constexpr std::array<MCClassicCover, 3> ClassicCoversByDesign{{
        {"c_dialog", "", "a dialog drawn over its page, as 1998 drew its message boxes and the purchase dialog"},
        {"c_icon", "", "the unit the mouse carries, drawn over the page under it"},
        {"c_store", "art:logart/lsrupm10", "the empty seat over the MechWarrior picked up off their 'Mech's row"},
    }};

    /// <summary>
    /// The lists of the slide between two pages, a quarter of a second one page's picture over the other's: passed over,
    /// as both pages are checked at rest.
    /// </summary>
    constexpr std::array<std::string_view, 3> ClassicPassing{"c_slide_stage", "c_slide", "c_slide_over"};

    /// <summary>
    /// A CLASSIC list that scrolls: its pane shows the rows it scrolls past in part, cut at its top or foot, as 1998's
    /// MCScrollPane showed them (the stores, the inventory, the weapons in a unit's look, LOAD MAP's maps, the chat,
    /// BRIEFING's orders and READY AREA, the results' salvage).
    /// </summary>
    constexpr std::array<std::string_view, 8> ClassicScrolling{"c_store", "c_inventory", "c_look",  "c_list",
                                                               "c_chat",  "c_mission",   "c_ready", "c_salvage"};

    /// <summary>A line of words 1998's own layout cuts at its column (each 1998's words in its box, as release 12 drew).</summary>
    struct MCClassicCut
    {
        std::string_view Words;
        /// <summary>How many of 1998's pixels its column cuts off.</summary>
        float By = 0.0f;
        std::string_view Why;
    };

    constexpr std::array<MCClassicCut, 1> ClassicCutsByDesign{{
        {"{ ST SR Missile Pack", 2.0f,
         "1998's Clan short-range missile pack's name, a pixel and a half past the store's and the unit look's column"},
    }};

    /// <summary>
    /// Whether 1998's design cuts <paramref name="words"/> (in <paramref name="part"/>) where <paramref name="clip"/>
    /// cuts <paramref name="whole"/>: a scrolling list's row at its top or foot, or one of 1998's own names at its column.
    /// </summary>
    bool ClassicCutByDesign(std::string_view part, std::string_view words, const MCArea& whole, const MCArea& clip)
    {
        const bool sides = whole.Left < clip.Left - Slack || whole.Right > clip.Right + Slack;

        if (!sides)
        {
            return std::ranges::find(ClassicScrolling, part) != ClassicScrolling.end();
        }

        const bool onlyRight =
            whole.Left >= clip.Left - Slack && whole.Top >= clip.Top - Slack && whole.Bottom <= clip.Bottom + Slack;
        return onlyRight &&
               std::ranges::any_of(ClassicCutsByDesign, [&](const MCClassicCut& cut)
                                   { return cut.Words == words && whole.Right - clip.Right <= cut.By + Slack; });
    }

    /// <summary>No box round it: nothing cuts what lies within.</summary>
    constexpr float Unbounded = std::numeric_limits<float>::max();

    /// <summary>A thing a CLASSIC screen draws: its area as shown (the boxes round it cut it), on the window.</summary>
    struct MCClassicDrawn
    {
        MCArea Shown;
        /// <summary>Its words, for a line of words; empty for a picture or a fill.</summary>
        std::string Words;
        Rml::Element* Element = nullptr;
        size_t Order = 0;
        /// <summary>The drawn list it's in (a part of the screen: <c>c_store</c>), or its element's name.</summary>
        std::string Part;
    };

    constexpr const char* ListAttribute = "data-for";

    /// <summary>
    /// The drawn list a data-for's row element <paramref name="row"/> belongs to (RmlUi puts a list's rows before its
    /// template, which keeps the attribute, <c>d : c_store</c>, and their tag and classes), given
    /// <paramref name="template_"/>, the first template from it on among its siblings; empty for an element in no list.
    /// </summary>
    std::string ListOf(Rml::Element& row, Rml::Element* template_)
    {
        Rml::Element* from = row.HasAttribute(ListAttribute) ? &row : template_;

        if (from == nullptr || from->GetTagName() != row.GetTagName() || from->GetClassNames() != row.GetClassNames() ||
            !row.GetId().empty())
        {
            return {};
        }

        const std::string list = from->GetAttribute<Rml::String>(ListAttribute, "");
        const size_t colon = list.find(':');
        const size_t first = list.find_first_not_of(' ', colon == std::string::npos ? 0 : colon + 1);
        return first == std::string::npos ? std::string{} : list.substr(first);
    }

    /// <summary>
    /// <paramref name="area"/>, in <paramref name="element"/>'s own pixels (a CLASSIC stage's: 1998's), on the window:
    /// the window's corners projected onto its plane (its transforms and its holders' scale and move it, never turn it).
    /// </summary>
    MCArea OnWindow(Rml::Element& element, const MCArea& area, const MCArea& window)
    {
        Rml::Vector2f first{window.Left, window.Top};
        Rml::Vector2f last{window.Right, window.Bottom};

        if (!element.Project(first) || !element.Project(last) || std::abs(last.x - first.x) < Slack ||
            std::abs(last.y - first.y) < Slack)
        {
            return area;
        }

        const float across = (window.Right - window.Left) / (last.x - first.x);
        const float down = (window.Bottom - window.Top) / (last.y - first.y);
        return MCArea{window.Left + (area.Left - first.x) * across, window.Top + (area.Top - first.y) * down,
                      window.Left + (area.Right - first.x) * across, window.Top + (area.Bottom - first.y) * down};
    }

    /// <summary>Which sides of <paramref name="clip"/> cut <paramref name="line"/>, and by how many of 1998's pixels.</summary>
    std::string CutSides(const MCArea& line, const MCArea& clip)
    {
        std::string sides;
        const auto side = [&](const char* name, float by)
        {
            if (by > Slack)
            {
                sides += std::format("{}{} {:.0f}", sides.empty() ? "" : ", ", name, by);
            }
        };

        side("left", clip.Left - line.Left);
        side("right", line.Right - clip.Right);
        side("top", clip.Top - line.Top);
        side("foot", line.Bottom - clip.Bottom);
        return sides;
    }

    /// <summary>
    /// What a CLASSIC screen's <paramref name="element"/> and all it holds draw within <paramref name="clip"/> (its
    /// pixels): each line of words (cut by the boxes round it: a problem, but where 1998 cut it), each picture, each
    /// fill, in order, on the window.
    /// </summary>
    void GatherClassic(Rml::Element& element, const MCArea& clip, const MCArea& window, const std::string& part,
                       size_t& order, std::vector<MCClassicDrawn>& drawn, std::string& wrong)
    {
        if (!element.IsVisible())
        {
            return;
        }

        const size_t at = order++;
        const MCArea area = AreaOf(element, Rml::BoxArea::Border);

        if (element.IsClassSet(ClassicTextClass))
        {
            for (int i = 0; i < element.GetNumChildren(); ++i)
            {
                auto* text = dynamic_cast<Rml::ElementText*>(element.GetChild(i));

                if (text == nullptr)
                {
                    continue;
                }

                // A line of 1998's words fills its font's height (its line box): its glyph cells' top to their foot.
                for (const MCWordsLine& line : WordsLinesOf(*text))
                {
                    const MCArea whole{line.Area.Left, area.Top, line.Area.Right, area.Bottom};
                    const MCArea shown = whole.Meet(clip);

                    if (shown.Empty())
                    {
                        continue;
                    }

                    if (!whole.Within(clip) && !ClassicCutByDesign(part, line.Words, whole, clip))
                    {
                        wrong += std::format("'{}' in {} at ({:.0f}, {:.0f}) is cut: {}; ", line.Words, part,
                                             whole.Left, whole.Top, CutSides(whole, clip));
                    }

                    drawn.push_back({OnWindow(element, shown, window), line.Words, &element, at, part});
                }
            }

            return;
        }

        const Rml::Style::ComputedValues& values = element.GetComputedValues();

        // A translucent fill is a shade (release 12's darkening over what it drew: the unit box's, a store row's it
        // can't buy): the words under it still read, darker, as 1998 drew them.
        const uint8_t ground = values.background_color().alpha;
        const bool shade = ground > 0 && ground < OpaqueAlpha && !values.has_decorator();

        if (!shade && (element.GetTagName() == PictureTag || ground > 0 || values.has_decorator()))
        {
            if (const MCArea shown = area.Meet(clip); !shown.Empty())
            {
                drawn.push_back({OnWindow(element, shown, window), {}, &element, at, part});
            }
        }

        const MCArea inner = Clips(element) ? clip.Meet(AreaOf(element, Rml::BoxArea::Padding)) : clip;

        // Each child's template: the first from it on.
        std::vector<Rml::Element*> templates(static_cast<size_t>(element.GetNumChildren()), nullptr);

        for (int i = element.GetNumChildren() - 1; i >= 0; --i)
        {
            Rml::Element* child = element.GetChild(i);
            const size_t at = static_cast<size_t>(i);
            templates[at] = child->HasAttribute(ListAttribute) ? child
                            : at + 1 < templates.size()        ? templates[at + 1]
                                                               : nullptr;
        }

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            Rml::Element& child = *element.GetChild(i);
            const std::string list = ListOf(child, templates[static_cast<size_t>(i)]);

            if (std::ranges::find(ClassicPassing, list) != ClassicPassing.end())
            {
                continue;
            }

            GatherClassic(child, inner, window,
                          !list.empty()  ? list
                          : part.empty() ? NameOf(child)
                                         : part,
                          order, drawn, wrong);
        }
    }

    /// <summary>A thing drawn as its problems name it: its words, or its tag and picture.</summary>
    std::string ClassicNameOf(const MCClassicDrawn& thing)
    {
        if (!thing.Words.empty())
        {
            return std::format("'{}' in {}", thing.Words, thing.Part);
        }

        const std::string source = thing.Element->GetAttribute<Rml::String>("src", "");
        const std::string name = source.empty() ? NameOf(*thing.Element) : source;
        return name == thing.Part ? name : std::format("{} in {}", name, thing.Part);
    }

    /// <summary>
    /// A CLASSIC screen's problems (<see cref="MCRmlChecks::ClassicProblems"/>): its words cut by the boxes round them,
    /// anything it draws past the window, anything drawn after a line of words over it.
    /// </summary>
    void CheckClassic(Rml::Element& stage, const MCArea& window, std::string& wrong)
    {
        std::vector<MCClassicDrawn> drawn;
        size_t order = 0;
        GatherClassic(stage, MCArea{-Unbounded, -Unbounded, Unbounded, Unbounded}, window, {}, order, drawn, wrong);

        for (const MCClassicDrawn& thing : drawn)
        {
            if (!thing.Shown.Within(window))
            {
                wrong +=
                    std::format("{} lies past the window: ({:.0f}, {:.0f})-({:.0f}, {:.0f}); ", ClassicNameOf(thing),
                                thing.Shown.Left, thing.Shown.Top, thing.Shown.Right, thing.Shown.Bottom);
            }
        }

        for (const MCClassicDrawn& line : drawn)
        {
            if (line.Words.empty())
            {
                continue;
            }

            for (const MCClassicDrawn& over : drawn)
            {
                const bool byDesign =
                    std::ranges::any_of(ClassicCoversByDesign,
                                        [&over](const MCClassicCover& cover)
                                        {
                                            return cover.Part == over.Part &&
                                                   (cover.Picture.empty() || over.Element->GetAttribute<Rml::String>(
                                                                                 "src", "") == cover.Picture);
                                        });

                if (!byDesign && over.Order > line.Order && !InsideOf(line.Element, *over.Element) &&
                    over.Shown.Overlaps(line.Shown))
                {
                    wrong += std::format("{} lies over {}; ", ClassicNameOf(over), ClassicNameOf(line));
                }
            }
        }
    }

    /// <summary>The CLASSIC stages <paramref name="element"/> holds, itself counted.</summary>
    void StagesIn(Rml::Element& element, std::vector<Rml::Element*>& found)
    {
        if (element.GetTagName() == StageTag)
        {
            found.push_back(&element);
            return;
        }

        for (int i = 0; i < element.GetNumChildren(); ++i)
        {
            StagesIn(*element.GetChild(i), found);
        }
    }
}

namespace MCRmlChecks
{
    bool MCText::Passes(float unit) const
    {
        return Units * unit >= LeastUnits * unit - Slack && Contrast >= Need && !OnPicture && Inside && Whole;
    }

    std::vector<MCText> Texts(Rml::Context& context, float unit)
    {
        std::vector<MCText> found;
        const MCArea window = WindowOf(context);

        for (Rml::ElementDocument& document : ShownDocuments(context))
        {
            Walk(document, unit, window, window, found);
        }

        return found;
    }

    std::string BoxProblems(Rml::Context& context)
    {
        std::string wrong;
        const MCArea window = WindowOf(context);

        for (Rml::ElementDocument& document : ShownDocuments(context))
        {
            CheckBoxes(document, window, window, wrong);
            CheckCuts(document, window, MCHider{}, wrong);
            CheckCovers(document, window, wrong);
        }

        return wrong;
    }

    std::string Illegible(Rml::Context& context, float unit)
    {
        std::string failing;

        for (const MCText& text : Texts(context, unit))
        {
            if (!text.Passes(unit))
            {
                failing +=
                    std::format("'{}': {:.2f} units, {:.2f}:1 (needs {:.1f}){}{}{}\n", text.Words, text.Units,
                                text.Contrast, text.Need, text.OnPicture ? ", on a picture" : "",
                                text.Inside ? "" : ", outside the window", text.Whole ? "" : ", cut at the side");
            }
        }

        return failing;
    }

    std::string ClassicProblems(Rml::Context& context)
    {
        std::string wrong;
        const MCArea window = WindowOf(context);

        for (Rml::ElementDocument& document : ShownDocuments(context))
        {
            std::vector<Rml::Element*> stages;
            StagesIn(document, stages);

            for (Rml::Element* stage : stages)
            {
                CheckClassic(*stage, window, wrong);
            }
        }

        return wrong;
    }

    std::string RhythmProblems(Rml::Context& context, float unit)
    {
        std::string wrong;
        const MCArea window = WindowOf(context);

        for (Rml::ElementDocument& document : ShownDocuments(context))
        {
            std::vector<MCMark> marks;
            MarksOf(document, window, marks);
            CheckPageTops(document, marks, unit, wrong);
            CheckHintLine(document, window, unit, wrong);
            CheckFirstLines(document, window, unit, wrong);
            CheckLabels(document, marks, window, unit, wrong);
        }

        return wrong;
    }
}
