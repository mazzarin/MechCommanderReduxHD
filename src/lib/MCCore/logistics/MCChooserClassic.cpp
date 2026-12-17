#include "stdafx.h"
#include "logistics/MCChooserClassic.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCChatView.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlModel.h"
#include "ui/MCRmlScreen.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>

namespace
{
    using namespace MCClassicTokens::Chooser;
    using MCClassicTokens::Colour::Black;
    using MCClassicTokens::Screen::ScreenHeight;
    using MCClassicTokens::Screen::ScreenWidth;
    using MCClassicTokens::Scroll::RepeatMs;
    using MCClassicTokens::Scroll::SliderWidth;

    /// <summary>The main menu's painting, as 0.7.3's LOAD MAP stood on it, and its window grown to the left.</summary>
    constexpr std::string_view PaintingArt = "art:mm_bkgd";
    constexpr std::string_view WindowArt = "../art/load_window.png";
    /// <summary>RmlUi's left mouse button.</summary>
    constexpr int LeftButton = 0;

    int LineHeight()
    {
        return LgWhiteFont->Height() + LineGap;
    }

    int ArgumentOf(const Rml::VariantList& arguments, size_t at)
    {
        return arguments.size() > at ? static_cast<int>(arguments[at].Get<float>()) : 0;
    }
}

MCChooserClassic::MCChooserClassic(MCRmlScreen& screen, std::string title)
    : _Screen(screen), _Title(std::move(title)), _Scroll(PaneHeight)
{
}

template <typename T> void MCChooserClassic::Keep(const char* name, T& value, T now)
{
    if (!_Model.has_value())
    {
        return;
    }

    if constexpr (std::is_same_v<T, std::vector<MCDrawn>>)
    {
        if (!MCPainter::Finish(now, value))
        {
            return;
        }
    }

    _Model->get().Keep(name, value, std::move(now));
}

void MCChooserClassic::Bind(MCRmlModel& model)
{
    _Model = model;
    model.Value("c_stage_width", _StageWidth);
    model.Value("c_wide", _Wide);
    model.Value("c_left", _Left);
    MCPainter::Bind(model, "c_look", _Look);
    MCPainter::Bind(model, "c_list", _ListDrawn);

    // The list's mouse: a press on a row picks it and on the column scrolls, a second press loads the one picked, the
    // wheel turns it; a slider held goes with the mouse wherever it is.
    model.Event("c_list_press",
                [this](const Rml::VariantList& arguments)
                {
                    if (ArgumentOf(arguments, 2) == LeftButton)
                    {
                        Press(ArgumentOf(arguments, 0) - _Left - PaneLeft, ArgumentOf(arguments, 1) - PaneTop);
                    }
                });
    model.Event("c_list_twice",
                [this](const Rml::VariantList& arguments)
                {
                    const int x = ArgumentOf(arguments, 0) - _Left - PaneLeft;

                    if (x < PaneWidth - SliderWidth && _Presses > 1 && _Picked >= 0 &&
                        RowAt(ArgumentOf(arguments, 1) - PaneTop) == _Picked && Loading)
                    {
                        Loading();
                    }
                });
    model.Event("c_list_drag",
                [this](const Rml::VariantList& arguments)
                {
                    _MouseY = ArgumentOf(arguments, 0) - PaneTop;

                    if (_Scroll.Grabbed())
                    {
                        _Scroll.Drag(_MouseY);
                    }
                });
    model.Event("c_list_release", [this](const Rml::VariantList&) { _Scroll.Release(true); });
    model.Event("c_list_wheel",
                [this](const Rml::VariantList& arguments)
                {
                    // A trackpad's small turns add up to parts of a notch, as BRIEFING's panes take them.
                    _Wheel += (!arguments.empty() ? arguments[0].Get<float>() : 0.0f) *
                              static_cast<float>(MCClassicParts::WheelParts);
                    const float parts = std::trunc(_Wheel);
                    _Wheel -= parts;
                    _Scroll.Wheel(static_cast<int>(parts));
                });
}

std::string MCChooserClassic::Fitting(size_t box, std::span<const std::string> forms)
{
    if (forms.empty() || box >= BoxWidth.size())
    {
        return std::string();
    }

    const int room = BoxWidth[box] - 2 * BoxInset;
    const auto fits =
        std::ranges::find_if(forms, [room](const std::string& form) { return LgWhiteFont->Width(form) <= room; });
    return fits != forms.end() ? *fits : forms.back();
}

void MCChooserClassic::List(const std::vector<MCRow>& rows, int picked, MCBoxes boxes)
{
    const bool anew = rows != _Rows || picked != _Picked;

    if (rows != _Rows)
    {
        _Rows = rows;
        _Presses = 0;
        // Never shorter than its pane (MCFileScrollPane's LayoutFiles).
        _Scroll.Show(std::max(static_cast<int>(_Rows.size()) * LineHeight(), PaneHeight), true);
    }

    _Picked = picked;
    _Boxes = std::move(boxes);

    if (anew && _Picked >= 0)
    {
        ScrollTo(_Picked);
    }
}

void MCChooserClassic::Show(MCRmlModel& model)
{
    _Model = model;

    if (_Scroll.HeldArrow() != 0 && MCClassicParts::NowMs() >= _RepeatAt)
    {
        _RepeatAt = MCClassicParts::NowMs() + RepeatMs;
        _Scroll.Repeat(_MouseY);
    }

    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    const int width = MCRmlClassic::FillingWidth(window.x, window.y);
    Keep("c_stage_width", _StageWidth, width);
    Keep("c_wide", _Wide, width - ScreenWidth);
    Keep("c_left", _Left, (width - ScreenWidth) / 2);
    PaintLook();
    PaintList();
}

void MCChooserClassic::PaintLook()
{
    std::vector<MCDrawn> look;
    MCPainter painter(look, _Left);

    // 1998's painting on its own 4:3 screen; a wider one has the main menu's alone (the document's), the same scene
    // painted on to the sides: 1998's on top of it would show its edges.
    if (_Wide == 0)
    {
        painter.Picture(0, 0, ScreenWidth, ScreenHeight, PaintingArt);
    }

    painter.Picture(GrownLeft, WindowTop, GrownWidth, WindowHeight, WindowArt);
    painter.Picture(GrownLeft + TitleLeft, WindowTop + TitleTop, TitleWidth, TitleHeight, _Title);
    Keep("c_look", _Look, std::move(look));
}

void MCChooserClassic::PaintList()
{
    std::vector<MCDrawn> drawn;
    MCPainter painter(drawn, _Left);
    painter.Fill(PaneLeft, PaneTop, PaneWidth, PaneHeight, Black);
    const int line = LineHeight();
    const int top = PaneTop - _Scroll.Offset();
    MCPainter pane = painter.Clipped(PaneLeft, PaneTop, PaneWidth - SliderWidth, PaneHeight);

    for (int at = 0; at < static_cast<int>(_Rows.size()); ++at)
    {
        const MCRow& row = _Rows[static_cast<size_t>(at)];
        const int y = top + at * line;

        if (y + line < PaneTop || y > PaneTop + PaneHeight)
        {
            continue;
        }

        const bool picked = at == _Picked;

        // The picked one's bar, from a pixel over its line to two short of the next (MCFileScrollPane's DrawFiles).
        if (picked)
        {
            pane.Fill(PaneLeft + BarLeft, y - 1, BarRight - BarLeft + 1, line, PickedBar);
        }

        const MCGuiFont& font = row.Kind == MCRow::MCKind::Heading          ? *LgBlueFont
                                : picked || row.Kind == MCRow::MCKind::Open ? *LgWhiteFont
                                                                            : *LgGreyFont;
        pane.Text(PaneLeft + NameLeft + row.Inset, y, font, row.Name);
    }

    MCClassicParts::PaintColumn(painter, PaneLeft + PaneWidth - SliderWidth, PaneTop, PaneHeight, _Scroll,
                                MCClassicParts::SplashColumn);

    for (size_t at = 0; at < _Boxes.size(); ++at)
    {
        painter.Fill(BoxLeft[at], BoxTop, BoxWidth[at], BoxHeight, Black);
        painter.Text(BoxLeft[at] + BoxInset, BoxTop + BoxInset, *LgWhiteFont, _Boxes[at], BoxWidth[at] - BoxInset);
    }

    Keep("c_list", _ListDrawn, std::move(drawn));
}

std::optional<int> MCChooserClassic::RowAt(int y) const
{
    const int row = (y + _Scroll.Offset()) / LineHeight();

    if (y < 0 || y >= PaneHeight || row >= static_cast<int>(_Rows.size()) ||
        _Rows[static_cast<size_t>(row)].Kind == MCRow::MCKind::Heading)
    {
        return std::nullopt;
    }

    return row;
}

std::optional<int> MCChooserClassic::Next(int from, int step) const
{
    const int count = static_cast<int>(_Rows.size());

    for (int at = from; at >= 0 && at < count; at += step)
    {
        // A campaign open has its co-op campaigns to pick, not itself.
        if (_Rows[static_cast<size_t>(at)].Kind == MCRow::MCKind::Choice)
        {
            return at;
        }
    }

    return std::nullopt;
}

void MCChooserClassic::Pick(int row)
{
    if (Picking && row != _Picked)
    {
        Picking(row);
    }
}

void MCChooserClassic::ScrollTo(int row)
{
    const int line = LineHeight();
    const int top = row * line;
    int offset = _Scroll.Offset();

    if (top >= offset && top + line <= offset + PaneHeight)
    {
        return;
    }

    offset = top < offset ? top : top + line - PaneHeight;
    _Scroll.SetScrollPos(static_cast<float>(offset) * static_cast<float>(MCClassicTokens::Parts::Percent) /
                         static_cast<float>(_Scroll.ContentHeight()));
}

void MCChooserClassic::Press(int x, int y)
{
    _MouseY = y;

    if (x >= PaneWidth - SliderWidth)
    {
        _Scroll.Press(y);
        _RepeatAt = MCClassicParts::NowMs() + RepeatMs;
        return;
    }

    if (const std::optional<int> row = RowAt(y); row.has_value())
    {
        ++_Presses;
        Pick(*row);
    }
}

std::optional<MCRmlScreen::MCDrawnList> MCChooserClassic::ListAt(Rml::Vector2i point) const
{
    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    const auto [stageX, stageY] = MCRmlClassic::StagePoint(window.x, window.y, point.x, point.y, _StageWidth);
    const int x = stageX - _Left - PaneLeft;
    const int y = stageY - PaneTop;

    if (!_Scroll.Scrolls() || x < 0 || x >= PaneWidth || y < 0 || y >= PaneHeight)
    {
        return std::nullopt;
    }

    return MCRmlScreen::MCDrawnList{
        .OnColumn = x >= PaneWidth - SliderWidth, .Offset = _Scroll.Offset(), .Length = _Scroll.ContentHeight()};
}

bool MCChooserClassic::ScrollList(float pixels)
{
    return _Scroll.Move(pixels /
                        MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), _StageWidth));
}

bool MCChooserClassic::Key(int key)
{
    const int last = static_cast<int>(_Rows.size()) - 1;
    const int page = PaneHeight / LineHeight() - 1;
    std::optional<int> row;

    switch (key)
    {
        case Rml::Input::KI_UP:
            row = Next(_Picked - 1, -1);
            break;
        case Rml::Input::KI_DOWN:
            row = Next(_Picked + 1, 1);
            break;
        case Rml::Input::KI_PRIOR:
            row = Next(std::max(_Picked - page, 0), 1);
            break;
        case Rml::Input::KI_NEXT:
            row = Next(std::min(_Picked + page, last), -1);
            break;
        case Rml::Input::KI_HOME:
            row = Next(0, 1);
            break;
        case Rml::Input::KI_END:
            row = Next(last, -1);
            break;
        default:
            return false;
    }

    if (row.has_value())
    {
        Pick(*row);
        // Picked already, its list scrolled away from it.
        ScrollTo(_Picked);
    }

    return true;
}

MCChooserClassic::MCSeen MCChooserClassic::Seen() const
{
    MCSeen seen{.Picked = _Picked, .Offset = _Scroll.Offset(), .Left = _Left, .Boxes = _Boxes};

    for (const MCRow& row : _Rows)
    {
        seen.Rows.push_back(MCChatView::AsUtf8(row.Name));
    }

    return seen;
}

std::pair<int, int> MCChooserClassic::PointOf(int row) const
{
    return {_Left + PaneLeft + PaneWidth / 4, PaneTop - _Scroll.Offset() + row * LineHeight() + LineHeight() / 2};
}
