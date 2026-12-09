#include "stdafx.h"
#include "logistics/MCClassicMatch.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogChat.h"
#include "main/MCLogistics.h"
#include "main/MCMPPlayerLights.h"
#include "MCPort.h"

#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <utility>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;

    /// <summary>The typed line's place in its box: from 20 in, a row 3 pixels under the last, its caret's first place.</summary>
    constexpr int32_t TextX = 0x14;
    constexpr int32_t FirstCaretX = 0x15;
    constexpr int32_t FirstRowLess = 0x18;
    constexpr int32_t RowGap = 3;
    /// <summary>
    /// Port-only (the user's, 9 Dec): the line's rows 3 under the box's top (release 12's 1 sat on its edge), its caret
    /// a row above them as release 12's was (its rows from 1, its caret from 0).
    /// </summary>
    constexpr int32_t TextTop = 3;
    constexpr int32_t CaretTop = TextTop - 1;

    /// <summary>A light's status pictures: on a team, and blinking (two, swapped every half second).</summary>
    constexpr std::string_view OnTeamLight = "art:logart/lsc_ph";
    constexpr std::array<std::string_view, 2> BlinkLights = {"art:logart/lsc_pg", "art:logart/lsc_pg1"};
    constexpr int32_t OnTeamStatus = 1;
    constexpr int32_t BlinkStatus = 2;
}

std::vector<MCClassicMatch::MCHistoryRun> MCClassicMatch::HistoryRuns(const MCLogChat& chat, int32_t width,
                                                                      int32_t from)
{
    MCSmuti& formatter = GuiSystem().TextFormatter;
    const int32_t height = HistoryHeight(width);
    std::vector<MCHistoryRun> runs;
    // Each line's strip as release 12 measured it when the line came (MCLogChat::AddLine: no port), stacked up from the
    // picture's bottom.
    int32_t moved = 0;

    for (size_t at = chat.Lines.size(); at-- > 0;)
    {
        const std::string& text = chat.Lines[at].Text;
        const int32_t used = formatter.Process(text, std::nullopt, width, 0);
        const int32_t bottom = height - 1 - moved;
        const int32_t top = bottom - used;
        moved += used;

        if (bottom < from)
        {
            break;
        }

        std::vector<MCSmuti::MCRun> written;
        formatter.Runs = written;
        formatter.Process(text, std::nullopt, width, top);
        formatter.Runs.reset();

        for (MCSmuti::MCRun& run : written)
        {
            const int32_t runHeight = run.Font != nullptr ? run.Font->Height() : 0;
            const int32_t shown = std::min(runHeight, bottom - run.Y + 1);

            if (run.Font == nullptr || shown <= 0 || run.Y + runHeight <= from)
            {
                continue;
            }

            runs.push_back(MCHistoryRun{.Run = std::move(run), .Shown = shown});
        }
    }

    return runs;
}

std::vector<MCClassicMatch::MCLight> MCClassicMatch::Lights(const std::vector<MCRoomModel::MCPlayer>& players)
{
    // A light a player, by id: lit while on a team; blinking once the player checked in.
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCMPPlayerLights> lights = logistics != nullptr ? logistics->PlayerLights : nullptr;
    std::vector<MCLight> shown;

    for (const MCRoomModel::MCPlayer& player : players)
    {
        const auto status = [&lights, &player]
        {
            if (lights == nullptr)
            {
                return 0;
            }

            const auto light = std::ranges::find(lights->PlayerIDs, player.Id);
            return light != lights->PlayerIDs.end()
                       ? lights->PlayerStatus[static_cast<size_t>(light - lights->PlayerIDs.begin())]
                       : 0;
        }();
        const std::string_view picture =
            status == BlinkStatus ? BlinkLights[(MCPort::Milliseconds() / LightBlinkMs) % BlinkLights.size()]
            : player.Team != MCRoomModel::NoTeam || status == OnTeamStatus ? OnTeamLight
                                                                           : std::string_view();
        shown.push_back(MCLight{.Number = static_cast<int>(shown.size()) + 1, .Status = std::string(picture)});
    }

    return shown;
}

int MCClassicMatch::LightAt(int x, size_t count)
{
    if (x < 0)
    {
        return 0;
    }

    const int light = x / MCClassicTokens::Lights::LightWidth;
    return static_cast<size_t>(light) < count ? light + 1 : 0;
}

void MCClassicMatch::TypeAtEnd(Rml::Element& box)
{
    auto* input = dynamic_cast<Rml::ElementFormControlInput*>(&box);

    if (input == nullptr)
    {
        return;
    }

    const int end = static_cast<int>(Rml::StringUtilities::LengthUTF8(input->GetValue()));
    int start = 0;
    int last = 0;
    input->GetSelection(&start, &last, nullptr);

    if (start != end || last != end)
    {
        input->SetSelectionRange(end, end);
    }
}

void MCClassicMatch::MCChatBox::Place(int32_t left, int32_t top, int32_t extra)
{
    if (left == _Left && top == _Top && extra == _Extra)
    {
        return;
    }

    _Left = left;
    _Top = top;
    _Extra = extra;
    Layout();
}

int32_t MCClassicMatch::MCChatBox::CaretHeight()
{
    return WhiteFont->Height() + RowGap + 1;
}

bool MCClassicMatch::MCChatBox::Update(bool focused, const std::string& typed, uint32_t now)
{
    // The keys came to the box: its blink starts from now (the caret as it was when they left).
    if (focused && !_Focused)
    {
        _FocusFrom = now;
        _Ticks = 0;
    }

    _Focused = focused;
    bool changed = false;

    // A key typed hides the caret, its blink's ticks running on (release 12's RestartBlink).
    if (typed != _Typed)
    {
        _TypedIn = true;
        _Typed = typed;
        _Caret = false;
        const std::vector<MCRow> rows = _Rows;
        Layout();
        changed = rows != _Rows;
    }

    // Each tick flips the caret of the box with the keys.
    if (focused)
    {
        const uint32_t ticks = (now - _FocusFrom) / CaretBlinkMs;
        _Caret = (ticks - _Ticks) % 2 == 1 ? !_Caret : _Caret;
        _Ticks = ticks;
    }

    return changed;
}

void MCClassicMatch::MCChatBox::Layout()
{
    const MCGuiFont& font = *WhiteFont;
    const int32_t firstRow = MCClassicTokens::ChatBox::Width + _Extra - FirstRowLess;
    const int32_t row = MCClassicTokens::ChatBox::Width + _Extra - TextX;
    const int32_t rowStep = RowGap + font.Height();

    // The line's rows: the first as far as fits beside TEAM, the rest as far as fit (at spaces when asked).
    const auto rows = [&font, firstRow, row](std::string_view line, bool atSpaces)
    {
        std::vector<std::string_view> broken;

        if (line.empty())
        {
            return broken;
        }

        int32_t fits = font.CharactersToWidth(line, firstRow, false);

        while (fits > 0 && std::cmp_less(fits, line.size()))
        {
            broken.push_back(line.substr(0, static_cast<size_t>(fits)));
            line.remove_prefix(static_cast<size_t>(fits));
            fits = font.CharactersToWidth(line, row, atSpaces);
        }

        broken.push_back(line);
        return broken;
    };

    // Drawn broken at spaces.
    _Rows.clear();
    int32_t rowTop = _Top + TextTop;

    for (const std::string_view text : rows(_Typed, true))
    {
        _Rows.push_back(MCRow{.X = _Left + TextX, .Y = rowTop, .Text = std::string(text)});
        rowTop += rowStep;
    }

    // The caret after the last row as release 12 measured its rows, without breaking at spaces.
    const std::vector<std::string_view> measured = rows(_Typed, false);
    _CaretX = _Left + (measured.empty() ? (_TypedIn ? TextX : FirstCaretX) : font.Width(measured.back()) + TextX + 1);
    _CaretY = _Top + CaretTop + (measured.empty() ? 0 : static_cast<int32_t>(measured.size() - 1) * rowStep);
}
