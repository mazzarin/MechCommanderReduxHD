#pragma once
// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): what release 12's (0.7.3's) match screens shared, laid out as
// it laid them out, for the CLASSIC room (MCRoomClassic) and a match's CLASSIC briefing (MCCampaignClassic): the chat's
// history (its MCLogChatWindow), the box a line is typed in with its caret (its MCLogChatInput), and the players'
// lights along the top (its MCMPPlayerLightsView).

#include "logistics/MCRoomModel.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCSmuti.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class MCLogChat;

namespace Rml
{
    class Element;
}

namespace MCClassicMatch
{
    /// <summary>
    /// A chat box's line typed at its end, as release 12's (MCLogChatInput: letters added at the end, Backspace the last
    /// one off, no keys or clicks to move in it): RmlUi's place in <paramref name="box"/> (a click's, an arrow's, a
    /// selection) put back at the end, where the caret is drawn.
    /// </summary>
    void TypeAtEnd(Rml::Element& box);

    /// <summary>Release 12's chat history picture: as many rows of its width as its 100000 bytes hold.</summary>
    inline constexpr int32_t HistoryBytes = 100000;

    /// <summary>Release 12's width of a match's history, the widest it was.</summary>
    inline constexpr int32_t HistoryMostWidth = 171;

    /// <summary>
    /// The history picture's rows at <paramref name="width"/> pixels across; on a wide window (port-only) as many as at
    /// release 12's width, or a short history would stand off the window's foot.
    /// </summary>
    constexpr int32_t HistoryHeight(int32_t width)
    {
        return HistoryBytes / std::min(width, HistoryMostWidth);
    }

    /// <summary>A piece of the history's text in its picture (its top 0): the formatter's run, its rows shown.</summary>
    struct MCHistoryRun
    {
        MCSmuti::MCRun Run;
        /// <summary>Its rows shown from its top (the line's strip ends under it).</summary>
        int32_t Shown = 0;
    };

    /// <summary>
    /// The chat's lines as release 12's history drew them in its picture <paramref name="width"/> wide: each laid out
    /// by the game's text formatter (MCSmuti) at the picture's width as the line came, the newest at the bottom, each
    /// written into its strip, nothing of it below the strip's end; those that end above row <paramref name="from"/>
    /// left out.
    /// </summary>
    std::vector<MCHistoryRun> HistoryRuns(const MCLogChat& chat, int32_t width, int32_t from);

    /// <summary>
    /// The players' lights along the top (release 12's MCSessionScreen and MCMPPlayerLights): a light a player, by the
    /// room's order, its status's picture over it (none, on a team, or blinking once the player checked in).
    /// </summary>
    struct MCLight
    {
        int Number = 0;
        std::string Status;

        bool operator==(const MCLight&) const = default;
    };

    /// <summary>A light's picture by its number (<c>art:logart/lsc_p3</c>).</summary>
    inline constexpr std::string_view LightFormat = "art:logart/lsc_p{}";

    std::vector<MCLight> Lights(const std::vector<MCRoomModel::MCPlayer>& players);

    /// <summary>The light under (<paramref name="x"/>, from the lights' row's left) of <paramref name="count"/>: its number, 0 for none.</summary>
    int LightAt(int x, size_t count);

    /// <summary>
    /// Release 12's chat box (MCLogChatInput) at its top left, 184 wide (and as much wider as the column it sits in on
    /// a wide stage): its line from 20 in, the first row beside the TEAM button, the rest broken at spaces a few pixels
    /// apart; its caret a pixel after the text, a line and three rows tall, flipped every 530 ms from when the box took
    /// the keys and hidden by each key (release 12 drew its "on" in the box's black).
    /// </summary>
    class MCChatBox
    {
    public:
        /// <summary>A row of the line typed: its top left on the screen and its words (the chat's bytes).</summary>
        struct MCRow
        {
            int32_t X = 0;
            int32_t Y = 0;
            std::string Text;

            bool operator==(const MCRow&) const = default;
        };

        /// <summary>The TEAM button's pictures (up, lit, pressed in).</summary>
        static constexpr std::array<std::string_view, 3> TeamArt = {"art:lsbdw05", "art:lsbdw06", "art:lsbdw07"};

        /// <summary>The box at (<paramref name="left"/>, <paramref name="top"/>) on the screen, <paramref name="extra"/> wider.</summary>
        void Place(int32_t left, int32_t top, int32_t extra);
        /// <summary>
        /// The box this frame: whether it has the keys, the line in it (the chat's bytes), the time; whether its rows
        /// changed.
        /// </summary>
        bool Update(bool focused, const std::string& typed, uint32_t now);
        /// <summary>
        /// Port-only (the user's, 9 Dec): the line in <paramref name="say"/> (the chat's bytes), letters typed past the
        /// rows the box holds taken off again, as the battle's chat refuses a third row. A longer line it was given
        /// (<see cref="Take"/>, or a window made narrower) stays whole, its end shown. Placed first.
        /// </summary>
        std::string Typed(Rml::Element& say);
        /// <summary>Port-only: the line MODERN's box had (ui/MCMenusStyle.h), kept whole however long.</summary>
        void Take(const std::string& value) { _Value = value; }

        const std::vector<MCRow>& Rows() const { return _Rows; }
        bool CaretOn() const { return _Caret; }
        int32_t CaretX() const { return _CaretX; }
        int32_t CaretY() const { return _CaretY; }
        /// <summary>The caret's height: a line's and three rows (VfxLineDraw's both ends).</summary>
        static int32_t CaretHeight();

    private:
        void Layout();
        /// <summary>The line's rows: the first as far as fits beside TEAM, the rest as far as fit (at spaces when asked).</summary>
        std::vector<std::string_view> Broken(std::string_view line, bool atSpaces) const;
        /// <summary>The line's end, as much as the box's rows hold.</summary>
        std::string_view EndShown() const;

        /// <summary>None until placed (the first place lays the box out).</summary>
        int32_t _Left = -1;
        int32_t _Top = 0;
        int32_t _Extra = 0;
        /// <summary>The letters' share of their place (MCRmlGameFonts::MCLettering) the caret was put by.</summary>
        float _Share = 1.0f;
        std::string _Typed;
        /// <summary>The line's value as last read (UTF-8).</summary>
        std::string _Value;
        bool _TypedIn = false;
        bool _Focused = false;
        uint32_t _FocusFrom = 0;
        uint32_t _Ticks = 0;
        bool _Caret = false;
        int32_t _CaretX = 0;
        int32_t _CaretY = 0;
        std::vector<MCRow> _Rows;
    };

    /// <summary>What a chat's laid-out history was made of: the chat's state (MCLogChat::Version) and the width.</summary>
    struct MCHistoryFrom
    {
        uint64_t Version = 0;
        int32_t Width = 0;

        bool operator==(const MCHistoryFrom&) const = default;
    };

    /// <summary>
    /// The chat's history laid out again in <paramref name="runs"/> when it has new lines (or a clear) or a new
    /// <paramref name="width"/> since <paramref name="from"/>; a new width's shown from its end, as release 12's was set up.
    /// </summary>
    void FollowHistory(const MCLogChat& chat, int32_t width, std::optional<MCHistoryFrom>& from,
                       std::vector<MCHistoryRun>& runs, MCClassicParts::MCScroll& scroll);

    /// <summary>
    /// Release 12's chat window as BRIEFING and the room draw it: its frame along its foot, the history in its pane with
    /// its scroll bar, and the box with the line typed, its caret and TEAM.
    /// </summary>
    struct MCChatWindow
    {
        int Left = 0;
        int Top = 0;
        int Height = 0;
        /// <summary>How much wider than 1998's its column is (a wide stage).</summary>
        int Extra = 0;
        const std::vector<MCHistoryRun>& Runs;
        const MCClassicParts::MCScroll& Scroll;
        const MCChatBox& Box;
        /// <summary>TEAM's picture (MCChatBox::TeamArt's); none where the page's own button is TEAM.</summary>
        std::optional<size_t> Team;
    };

    void PaintChatWindow(MCPainter& painter, const MCChatWindow& chat);
}
