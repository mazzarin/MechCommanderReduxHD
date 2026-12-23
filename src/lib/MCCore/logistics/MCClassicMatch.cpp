#include "stdafx.h"
#include "logistics/MCClassicMatch.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogChat.h"
#include "main/MCLogistics.h"
#include "main/MCMPPlayerLights.h"
#include "ui/MCRmlGameFonts.h"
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
    using namespace MCClassicTokens::ChatBox;

    /// <summary>An input's line (RmlUi's attribute).</summary>
    constexpr const char* ValueAttribute = "value";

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
        // Port-only (the 0.8.6 trial's playtest): a game's notice sent as its player's line ("MAZZARIN2: is now the
        // server.") drawn as the game's own lines are, no sayer in front, as the remade chat shows it.
        const MCLogChat::HistoryLine& line = chat.Lines[at];
        const std::string text = MCChatView::NoticeBytes(line.Text, line.Sender, line.Kind).value_or(line.Text);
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

    // Always put there: a value the game sets (a cleared RP box's 0) leaves RmlUi's caret before it, its selection saying
    // otherwise.
    const int end = static_cast<int>(Rml::StringUtilities::LengthUTF8(input->GetValue()));
    input->SetSelectionRange(end, end);
}

void MCClassicMatch::MCChatBox::Place(int32_t left, int32_t top, int32_t extra)
{
    // The caret stands by the letters as they're drawn, which a window's size changes.
    const float share = MCRmlGameFonts::Lettering().Share;

    if (left == _Left && top == _Top && extra == _Extra && share == _Share)
    {
        return;
    }

    _Share = share;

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

std::vector<std::string_view> MCClassicMatch::MCChatBox::Broken(std::string_view line, bool atSpaces) const
{
    const MCGuiFont& font = *WhiteFont;
    // Letters a hair larger than their place (a view just short of a whole scale) have that much less of it.
    const float larger = std::max(MCRmlGameFonts::Lettering().Share, 1.0f);
    const auto fitted = [larger](int32_t width) { return static_cast<int32_t>(static_cast<float>(width) / larger); };
    const int32_t firstRow = fitted(MCClassicTokens::ChatBox::Width + _Extra - FirstRowLess);
    const int32_t row = fitted(MCClassicTokens::ChatBox::Width + _Extra - TextX);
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

        // Port-only (the user's, 9 Dec): a word longer than a row broken where the row ends (release 12's ran on past
        // the box).
        if (fits <= 0)
        {
            fits = font.CharactersToWidth(line, row, false);
        }
    }

    broken.push_back(line);
    return broken;
}

std::string MCClassicMatch::MCChatBox::Typed(Rml::Element& say)
{
    Rml::String value = say.GetAttribute<Rml::String>(ValueAttribute, "");

    if (value == _Value)
    {
        return MCChatView::AsChatBytes(value);
    }

    std::string typed = MCChatView::AsChatBytes(value);
    bool cut = false;

    // A letter at a time off the end (a whole UTF-8 character) until the rows fit, or it's as long as it was.
    while (value.size() > _Value.size() && Broken(typed, true).size() > MostRows)
    {
        size_t end = value.size() - 1;

        while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80)
        {
            end--;
        }

        value.resize(end);
        typed = MCChatView::AsChatBytes(value);
        cut = true;
    }

    if (cut)
    {
        say.SetAttribute(ValueAttribute, value);
    }

    _Value = value;
    return typed;
}

std::string_view MCClassicMatch::MCChatBox::EndShown() const
{
    std::string_view shown = _Typed;

    while (Broken(shown, true).size() > MostRows)
    {
        shown.remove_prefix(1);
    }

    return shown;
}

void MCClassicMatch::MCChatBox::Layout()
{
    const MCGuiFont& font = *WhiteFont;
    const int32_t rowStep = RowGap + font.Height();

    // Drawn broken at spaces.
    _Rows.clear();
    const std::string_view shown = EndShown();
    int32_t rowTop = _Top + TextTop;

    for (const std::string_view text : Broken(shown, true))
    {
        _Rows.push_back(MCRow{.X = _Left + TextX, .Y = rowTop, .Text = std::string(text)});
        rowTop += rowStep;
    }

    // The caret after the last row as release 12 measured its rows, without breaking at spaces.
    const std::vector<std::string_view> measured = Broken(shown, false);
    _CaretX = _Left + (measured.empty() ? (_TypedIn ? TextX : FirstCaretX)
                                        : MCRmlGameFonts::WidthShown(font, measured.back()) + TextX + 1);
    _CaretY = _Top + CaretTop + (measured.empty() ? 0 : static_cast<int32_t>(measured.size() - 1) * rowStep);
}

void MCClassicMatch::FollowHistory(const MCLogChat& chat, int32_t width, std::optional<std::array<size_t, 3>>& from,
                                   std::vector<MCHistoryRun>& runs, MCClassicParts::MCScroll& scroll)
{
    const std::array<size_t, 3> now = {chat.LinesAdded, chat.Clears, static_cast<size_t>(width)};

    if (from == now)
    {
        return;
    }

    const bool fresh = !from.has_value() || (*from)[2] != now[2];
    from = now;
    runs = HistoryRuns(chat, width, 0);

    if (fresh)
    {
        constexpr float End = 100.0f;
        scroll.Show(HistoryHeight(width), false);
        scroll.SetScrollPos(End);
    }
}

void MCClassicMatch::PaintChatWindow(MCPainter& painter, const MCChatWindow& chat)
{
    using namespace MCClassicTokens::Campaign;
    MCPainter window = painter.At(chat.Left, chat.Top);
    const int frameTop = chat.Height - ChatFrameHeight;
    const int paneHeight = chat.Height - (ChatHeight - ChatPaneHeight);

    // Its frame along its bottom, cut at its edge.
    MCPainter frame = window.Clipped(0, frameTop, ChatWidth + chat.Extra, ChatFrameHeight);

    if (chat.Extra > 0)
    {
        frame.PictureWidened(0, frameTop, ChatFrameWidth, ChatFrameHeight, ChatFrameArt, chat.Extra, ChatFrameBand);
    }
    else
    {
        frame.Picture(0, frameTop, ChatFrameWidth, ChatFrameHeight, ChatFrameArt);
    }

    // The history in its pane, scrolled; each run cut at its line's strip.
    const int historyWidth = ChatHistoryWidth + chat.Extra;
    window.Fill(ChatInset, ChatInset, historyWidth, paneHeight, Black);
    const int offset = chat.Scroll.Offset();
    MCPainter view = window.Clipped(ChatInset, ChatInset, historyWidth, paneHeight).At(ChatInset, ChatInset - offset);

    MCClassicParts::MCRunPlaces places;

    for (const MCHistoryRun& piece : chat.Runs)
    {
        const MCSmuti::MCRun& run = piece.Run;
        const int left = places.LeftOf(run);

        if (run.Y + piece.Shown <= offset || run.Y >= offset + paneHeight)
        {
            continue;
        }

        view.Clipped(left, run.Y, MCPainter::Uncut, piece.Shown).Text(left, run.Y, *run.Font, run.Text);
    }

    MCClassicParts::PaintColumn(window, ChatInset + historyWidth, ChatInset, paneHeight, chat.Scroll);

    // The box: its black, TEAM, the line's rows and the caret.
    const int boxTop = chat.Height - ChatBoxUp;
    window.Fill(ChatInset, boxTop, ChatPaneWidth + chat.Extra, MCClassicTokens::ChatBox::Height, Black);

    if (chat.Team.has_value())
    {
        window.Picture(ChatInset + TeamLeft, boxTop + TeamTop, TeamWidth, TeamHeight, MCChatBox::TeamArt[*chat.Team]);
    }

    for (const MCChatBox::MCRow& row : chat.Box.Rows())
    {
        painter.Text(row.X, row.Y, *WhiteFont, row.Text);
    }

    if (chat.Box.CaretOn())
    {
        painter.Fill(chat.Box.CaretX(), chat.Box.CaretY(), CaretWidth, MCChatBox::CaretHeight(), CaretColour);
    }
}
