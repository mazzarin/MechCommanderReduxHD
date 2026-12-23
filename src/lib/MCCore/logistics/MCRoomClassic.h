#pragma once
// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the room as release 12 (0.7.3) drew it, pixel for pixel, as an
// RmlUi document (ui/classic/room.rml) over the room's model: its values laid out as the 1998 room laid out its own
// (the chat by the game's own text formatter, MCSmuti; names numbered by the lights' order), and its controls' work
// handed to the room's screen (MCRoomScreen), which does the same work for both styles.

#include "lib/MCOptionalRef.h"
#include "logistics/MCClassicMatch.h"
#include "logistics/MCRoomModel.h"
#include "ui/MCRmlScreen.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCLogChat;
class MCRmlModel;
class MCRoomScreen;

/// <summary>The CLASSIC room's values in the room's model, and its controls.</summary>
class MCRoomClassic
{
public:
    /// <summary>The CLASSIC room's document.</summary>
    static constexpr const char* Document = "classic/room.rml";

    /// <summary>A player's light along the top: its number's picture and its status's (none, on a team, blinking).</summary>
    using MCLight = MCClassicMatch::MCLight;

    /// <summary>
    /// A slot of MATCH OPTIONS' list, two lines high (release 12's MCLogOptionList): an option with its setting's box, a
    /// heading, or a held reason's further lines.
    /// </summary>
    /// <summary>Port-only (the 0.8.6 trial's playtest): a co-op room's DIFFICULTY's slot's row, no match option's.</summary>
    static constexpr int DifficultyRow = -2;

    struct MCOptionSlot
    {
        /// <summary>MatchOptionRows' row; -1 for none (a heading, a reason's line); a co-op room's DIFFICULTY's own.</summary>
        int Row = -1;
        /// <summary>Its first line's words and its second's, each with its look (room.rcss's).</summary>
        std::string First;
        std::string FirstLook;
        std::string Second;
        std::string SecondLook;
        bool Setting = false;
        std::string Value;
        /// <summary>The player changes it here: its box lights under the mouse.</summary>
        bool Can = false;
        /// <summary>Held: its name and value dim.</summary>
        bool Dim = false;

        bool operator==(const MCOptionSlot&) const = default;
    };

    /// <summary>A line of the foot's box, centred in it.</summary>
    struct MCFootRow
    {
        std::string Text;
        int Left = 0;
        int Top = 0;

        bool operator==(const MCFootRow&) const = default;
    };

    /// <summary>What the room's screen worked out for both styles, each frame.</summary>
    struct MCFoot
    {
        bool Hosting = false;
        bool CanTeams = false;
        bool CanForces = false;
        /// <summary>BEGIN PLANNING on: the host's start (or LET IN) can go.</summary>
        bool CanBegin = false;
        bool CanTeamChat = false;
        /// <summary>The host's button is LET IN, MCO's players waiting.</summary>
        bool LetsIn = false;
        /// <summary>
        /// Port-only: whom or what the room waits for, in 1998's capitals and the game fonts' characters
        /// (MCFontGlyphs::TextOf); empty when it waits for nothing.
        /// </summary>
        std::string Waits;
        /// <summary>Port-only: a co-op campaign's difficulty in 1998's capitals, the room being one's; none for a match's.</summary>
        std::optional<std::string> Difficulty;
        /// <summary>Port-only: the host may set it here (MCCoopSession::CanSetDifficulty).</summary>
        bool CanDifficulty = false;
        /// <summary>The update's line in 1998's capitals; empty with none.</summary>
        std::string Update;
    };

    explicit MCRoomClassic(MCRoomScreen& screen);

    /// <summary>For the tests: how the skin stands.</summary>
    struct MCSeen
    {
        /// <summary>How much wider than 640 the stage is.</summary>
        int Wide = 0;
        bool OptionsFront = false;
        int FirstOption = 0;
        int OptionSlots = 0;
        std::string Ticker;
        /// <summary>The red line over the ticker: what the mouse is on does (empty for the ticker).</summary>
        std::string Help;
        bool TeamChat = false;
        int ChatOffset = 0;
        /// <summary>The chat's tab lit behind MATCH OPTIONS' (it blinks for a line not seen).</summary>
        bool ChatBlink = false;
        /// <summary>The times MATCH OPTIONS' rows were made.</summary>
        uint64_t OptionsMade = 0;
        /// <summary>The foot's box's lines, as drawn (UTF-8); none while it waits for nothing.</summary>
        std::vector<std::string> Waits;
    };

    MCSeen Seen() const;

    /// <summary>
    /// Port-only: the chat's history or MATCH OPTIONS under the window's pixel <paramref name="point"/>, while it has more
    /// than it shows (MCRmlScreen::DrawnListAt); and it scrolled (MCRmlScreen::ScrollDrawnList).
    /// </summary>
    std::optional<MCRmlScreen::MCDrawnList> ListAt(Rml::Vector2i point) const;
    bool ScrollList(int which, float pixels);

    /// <summary>The CLASSIC values and events put in the room's model.</summary>
    void Bind(MCRmlModel& model);
    /// <summary>The RP box of <paramref name="team"/>, the host's, typed in.</summary>
    void TypedPoints(int8_t team, const std::string& typed) const;
    /// <summary>TEAM pressed in: a line typed in the chat's box is for the team (release 12's MCLogChatInput).</summary>
    bool TeamChat() const { return _TeamChat; }
    /// <summary>The RP boxes' ids (<paramref name="at"/> 0 for team 1).</summary>
    static const char* PointsId(size_t at);
    /// <summary>Which of them has id <paramref name="id"/>; past the last when none does.</summary>
    static size_t PointsAt(std::string_view id);
    /// <summary>
    /// Port-only (SPEC-menus.md's INTERFACE STYLE): the room switched to MODERN: the model let go, what's held with it; the
    /// rest (its lists' scrolls, its ticker) kept for the way back, where <see cref="Bind"/> takes the new model.
    /// </summary>
    void Unbind();
    /// <summary>Port-only: MATCH OPTIONS' tab in front or the chat's, and TEAM pressed in or not, as MODERN had them.</summary>
    void Take(bool optionsFront, bool teamChat, const std::string& typed);
    /// <summary>As the room opens: on its chat, as release 12's did.</summary>
    void OnShow();
    /// <summary>TEAM out: the next line typed goes to everyone.</summary>
    void SayToAll();
    /// <summary>The values as the room stands, the model told of those that changed; a held spinner stepped.</summary>
    void Show(MCRmlModel& model, const MCFoot& foot);

private:
    /// <summary>A spinner held: its team and way, and when it steps next (release 12's MCLogSpinnerButton).</summary>
    struct MCSpin
    {
        int8_t Team = MCRoomModel::Team1;
        int Step = 0;
        uint32_t NextMs = 0;
    };

    template <typename T> void Keep(MCRmlModel& model, const char* name, T& value, T now);
    /// <summary>A value changed from an event, the model told.</summary>
    template <typename T> void Set(const char* name, T& value, T now);
    void ShowTop(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players);
    /// <summary>The stage as wide as the window, its left column taking what's past 640, and that column's pictures.</summary>
    void ShowStage(MCRmlModel& model);
    void ShowMission(MCRmlModel& model);
    void ShowTeams(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players, const MCFoot& foot);
    void ShowChat(MCRmlModel& model);
    void ShowFoot(MCRmlModel& model, const MCFoot& foot);
    void ShowOptions(MCRmlModel& model, const MCFoot& foot);
    /// <summary>The chat box's typed line and the caret of the box with the keys, as release 12 drew them.</summary>
    void ShowTyping(MCRmlModel& model);
    /// <summary>MATCH OPTIONS' slots as the match plays its options now.</summary>
    std::vector<MCOptionSlot> OptionSlots(const MCFoot& foot) const;
    /// <summary>The list scrolled to slot <paramref name="first"/> at its top, as far as it goes.</summary>
    void ScrollOptions(int first);
    /// <summary>Port-only: whether MATCH OPTIONS has more than it shows.</summary>
    bool OptionsScroll() const;
    /// <summary>The thumb's height, and how far down its track it goes, for the list's slots.</summary>
    int ThumbHeight() const;
    /// <summary>
    /// The chat's scroll bar's top, in the stage's units, which RmlUi gives an event's mouse in too (through the
    /// stage's scale).
    /// </summary>
    int ChatBarTop() const;
    void PressTab(bool options);
    void PressSpin(int8_t team, int step);
    static void Spin(int8_t team, int step);
    void PressTech(int8_t team, int8_t techBase);

    MCRoomScreen& _Screen;
    MCOptionalRef<MCRmlModel> _Model;
    std::optional<MCSpin> _Spinning;
    bool _Hosting = false;
    bool _CanForces = false;
    bool _CanTeamChat = false;

    std::string _Ticker;
    std::string _Clock;
    std::vector<MCLight> _Lights;
    bool _OptionsFront = false;
    /// <summary>MATCH OPTIONS' list: its slots, the first shown, its boxes' places, its thumb, and the thumb held.</summary>
    std::vector<MCOptionSlot> _Options;
    /// <summary>What the options' rows were last made from: made again only when it changes.</summary>
    struct MCOptionsFrom
    {
        std::vector<uint32_t> Played;
        /// <summary>The players' names, which a held option's reason gives.</summary>
        std::vector<std::string> Names;
        std::optional<std::string> Difficulty;
        bool CanDifficulty = false;
        int Wide = 0;
        bool Hosting = false;

        bool operator==(const MCOptionsFrom&) const = default;
    };

    std::optional<MCOptionsFrom> _OptionsFrom;
    uint64_t _OptionsMade = 0;
    int _OptFirst = 0;
    int _OptBoxLeft = 0;
    int _OptBoxWidth = 0;
    int _OptThumbTop = 0;
    int _OptThumbHeight = 0;
    std::string _OptHint;
    struct MCThumbHeld
    {
        int Y = 0;
        int First = 0;
    };

    std::optional<MCThumbHeld> _ThumbHeld;
    /// <summary>The stage's width and how much wider than 640 it is, and what the column's pictures were made for.</summary>
    int _StageWidth = MCClassicTokens::Screen::ScreenWidth;
    int _Wide = 0;
    std::optional<std::pair<int, bool>> _StageFrom;
    std::vector<MCDrawn> _Back;
    std::vector<MCDrawn> _Session;
    std::vector<MCDrawn> _ExitPlain;
    std::vector<MCDrawn> _ExitLit;
    std::vector<MCDrawn> _ExitHeld;
    /// <summary>Port-only: what a right-click does, on the ticker over its player while the mouse is on one to remove.</summary>
    std::string _Help;
    bool _ChatBlink = false;
    uint64_t _ChatSeen = 0;
    std::vector<MCClassicMatch::MCHistoryRun> _ChatRuns;
    std::optional<MCClassicMatch::MCHistoryFrom> _ChatFrom;
    MCClassicParts::MCScroll _ChatScroll;
    /// <summary>The mouse on the chat's scroll bar, in rows from its top.</summary>
    int _ChatMouse = 0;
    /// <summary>When the chat's held scroll arrow steps again (MCClassicParts::NowMs).</summary>
    uint64_t _ChatRepeatAt = 0;
    /// <summary>What's left of a notch of MATCH OPTIONS' wheel.</summary>
    float _OptWheel = 0.0f;
    /// <summary>Port-only: what's short of a slot, or past it, of the list moved by the pressed wheel or a finger.</summary>
    float _OptMoved = 0.0f;
    float _ChatWheel = 0.0f;
    std::vector<MCDrawn> _ChatDrawn;
    bool _TeamChat = false;
    /// <summary>
    /// The chat box (its line's rows and caret). The box with the keys, since when,
    /// and the RP box's blink's ticks so far; the RP box's figure; whether its caret shows.
    /// </summary>
    MCClassicMatch::MCChatBox _Box;
    std::string _FocusedId;
    std::string _PointsTyped;
    uint32_t _FocusFrom = 0;
    uint32_t _Ticks = 0;
    bool _PointsCaret = false;
    bool _PointsCaretOn = false;
    int _PointsCaretX = 0;
    std::string _Mission;
    std::string _Map;
    std::string _Time;
    std::string _MapPicture;
    std::vector<std::string> _Description;
    std::string _Points1;
    std::string _Points2;
    std::string _Each1;
    std::string _Each2;
    int _Tech1 = MCTechBase::InnerSphere;
    int _Tech2 = MCTechBase::Clan;
    /// <summary>The tech base toggle drawn over a team's others (the one clicked last is in front; CLAN at first).</summary>
    std::array<int, 2> _TechFront = {MCTechBase::Clan, MCTechBase::Clan};
    bool _LoadMapOn = false;
    bool _BeginOn = false;
    bool _LetsIn = false;
    std::string _WaitsFrom;
    /// <summary>The letters' share of their place (MCRmlGameFonts::MCLettering) they were centred by.</summary>
    float _WaitsShare = 1.0f;
    std::vector<MCFootRow> _Waits;
    int _WaitsTop = 0;
    int _WaitsHeight = 0;
    std::string _Update;
    int _UpdateLeft = 0;
};
