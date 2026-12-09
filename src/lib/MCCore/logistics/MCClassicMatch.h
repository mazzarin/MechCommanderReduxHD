#pragma once
// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): what release 12's (0.7.3's) match screens shared, laid out as
// it laid them out, for the CLASSIC room (MCRoomClassic) and a match's CLASSIC briefing (MCCampaignClassic): the chat's
// history (its MCLogChatWindow), the box a line is typed in with its caret (its MCLogChatInput), and the players'
// lights along the top (its MCMPPlayerLightsView).

#include "logistics/MCRoomModel.h"
#include "logistics/MCSmuti.h"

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

    /// <summary>The history picture's rows at <paramref name="width"/> pixels across.</summary>
    constexpr int32_t HistoryHeight(int32_t width)
    {
        return HistoryBytes / width;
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

    /// <summary>A light's left from the lights' left, and its size.</summary>
    inline constexpr int LightsLeft = 216;
    inline constexpr int LightWidth = 38;
    inline constexpr int LightHeight = 16;
    inline constexpr int StatusTop = 2;
    inline constexpr int StatusSize = 11;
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

        static constexpr int32_t Width = 184;
        static constexpr int32_t Height = 26;
        /// <summary>The TEAM button's place in the box, and its pictures (up, lit, pressed in).</summary>
        static constexpr int32_t TeamLeft = 1;
        static constexpr int32_t TeamTop = 1;
        static constexpr int32_t TeamWidth = 12;
        static constexpr int32_t TeamHeight = 26;
        static constexpr std::array<std::string_view, 3> TeamArt = {"art:lsbdw05", "art:lsbdw06", "art:lsbdw07"};
        /// <summary>The box that takes the keys: right of TEAM to the box's end less 4, as tall as the box less a row.</summary>
        static constexpr int32_t KeysLeft = 20;
        static constexpr int32_t KeysTop = 1;
        static constexpr int32_t KeysWidth = 160;
        static constexpr int32_t KeysHeight = 25;

        /// <summary>The box at (<paramref name="left"/>, <paramref name="top"/>) on the screen, <paramref name="extra"/> wider.</summary>
        void Place(int32_t left, int32_t top, int32_t extra);
        /// <summary>
        /// The box this frame: whether it has the keys, the line in it (the chat's bytes), the time; whether its rows
        /// changed.
        /// </summary>
        bool Update(bool focused, const std::string& typed, uint32_t now);

        const std::vector<MCRow>& Rows() const { return _Rows; }
        bool CaretOn() const { return _Caret; }
        int32_t CaretX() const { return _CaretX; }
        int32_t CaretY() const { return _CaretY; }
        /// <summary>The caret's height: a line's and three rows (VfxLineDraw's both ends).</summary>
        static int32_t CaretHeight();

    private:
        void Layout();

        /// <summary>None until placed (the first place lays the box out).</summary>
        int32_t _Left = -1;
        int32_t _Top = 0;
        int32_t _Extra = 0;
        std::string _Typed;
        bool _TypedIn = false;
        bool _Focused = false;
        uint32_t _FocusFrom = 0;
        uint32_t _Ticks = 0;
        bool _Caret = false;
        int32_t _CaretX = 0;
        int32_t _CaretY = 0;
        std::vector<MCRow> _Rows;
    };
}
