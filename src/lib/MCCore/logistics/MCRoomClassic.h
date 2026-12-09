#pragma once
// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the room as release 12 (0.7.3) drew it, pixel for pixel, as an
// RmlUi document (ui/classic/room.rml) over the room's model: its values laid out as the 1998 room laid out its own
// (the chat by the game's own text formatter, MCSmuti; names numbered by the lights' order), and its controls' work
// handed to the room's screen (MCRoomScreen), which does the same work for both styles.

#include "lib/MCOptionalRef.h"
#include "logistics/MCRoomModel.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCLogChat;
class MCRmlModel;
class MCRoomScreen;

/// <summary>
/// Port-only (CLASSIC): whether the room is release 12's (MCRoomClassic) under INTERFACE STYLE CLASSIC; off, the room
/// is the remade one in every style (you, 8 Dec: "I could see the session lobby staying modern no matter what"). Its
/// tool test (--classic-shots) turns it on.
/// </summary>
inline bool GClassicRoom = false;

/// <summary>The CLASSIC room's values in the room's model, and its controls.</summary>
class MCRoomClassic
{
public:
    /// <summary>The CLASSIC room's document.</summary>
    static constexpr const char* Document = "classic/room.rml";

    /// <summary>A piece of text where 1998 wrote it: its cell's top left, its font's family and height, its rows shown.</summary>
    struct MCRun
    {
        int X = 0;
        int Y = 0;
        std::string Family;
        int Height = 0;
        /// <summary>Its rows shown, from its top (the 1998 chat's message strip ends under it).</summary>
        int Shown = 0;
        std::string Text;

        bool operator==(const MCRun&) const = default;
    };

    /// <summary>A player's light along the top: its number's picture and its status's (none, on a team, blinking).</summary>
    struct MCLight
    {
        int Number = 0;
        std::string Status;

        bool operator==(const MCLight&) const = default;
    };

    /// <summary>A player's name in the list or a team's place (an open place has no player).</summary>
    struct MCName
    {
        bool Open = true;
        int Id = 0;
        int Number = 0;
        std::string Name;

        bool operator==(const MCName&) const = default;
    };

    /// <summary>A line of MATCH OPTIONS' list: the white font in one colour (1998's FontColors), cut as it was.</summary>
    struct MCText
    {
        int X = 0;
        int Y = 0;
        std::string Text;
        std::string Colour;

        bool operator==(const MCText&) const = default;
    };

    /// <summary>A box of MATCH OPTIONS' list filled in one colour (its frame, rules, scroll bar and setting boxes).</summary>
    struct MCBox
    {
        int X = 0;
        int Y = 0;
        int Width = 0;
        int Height = 0;
        std::string Colour;

        bool operator==(const MCBox&) const = default;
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
        /// <summary>The update's line in 1998's capitals; empty with none.</summary>
        std::string Update;
    };

    explicit MCRoomClassic(MCRoomScreen& screen);

    /// <summary>The CLASSIC values and events put in the room's model.</summary>
    void Bind(MCRmlModel& model);
    /// <summary>The RP box of <paramref name="team"/>, the host's, typed in.</summary>
    void TypedPoints(int8_t team, const std::string& typed);
    /// <summary>A chat line sent from the chat's box: to the team while TEAM is pressed in.</summary>
    void Said(const std::string& line);
    /// <summary>The RP boxes' ids (<paramref name="at"/> 0 for team 1).</summary>
    static const char* PointsId(size_t at);
    /// <summary>As the room opens: on its chat, as release 12's did.</summary>
    void OnShow();
    /// <summary>The values as the room stands, the model told of those that changed; a held spinner stepped.</summary>
    void Show(MCRmlModel& model, const MCFoot& foot);

    /// <summary>
    /// The chat's lines as release 12's history drew them: each laid out by the game's text formatter (MCSmuti) at the
    /// chat's width, the newest at the bottom, in the history's shown rows (top 0).
    /// </summary>
    static std::vector<MCRun> ChatRuns(const MCLogChat& chat);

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
    void ShowNames(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players);
    void ShowMission(MCRmlModel& model);
    void ShowTeams(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players, const MCFoot& foot);
    void ShowChat(MCRmlModel& model);
    void ShowFoot(MCRmlModel& model, const MCFoot& foot);
    void ShowOptions(MCRmlModel& model);
    /// <summary>The chat box's typed line and the caret of the box with the keys, as release 12 drew them.</summary>
    void ShowTyping(MCRmlModel& model);
    /// <summary>A point of the window (the menus' pixels) on MATCH OPTIONS' list (its top left 0, 0).</summary>
    std::pair<int, int> OnList(int x, int y) const;
    /// <summary>The option row a point of the list is on that the host can change; none for another point.</summary>
    std::optional<int32_t> ChangeableAt(int x, int y) const;
    void PressOption(int x, int y, int step);
    void PressTab(bool options);
    void PressSpin(int8_t team, int step);
    void Spin(int8_t team, int step);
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
    /// <summary>MATCH OPTIONS' list (release 12's MCLogOptionList): its slots (a row, or a part of a held reason's
    /// further lines), the first shown, the row under the mouse, and what it draws.</summary>
    struct MCSlot
    {
        int32_t Row = 0;
        int32_t Part = 0;
    };

    std::vector<MCSlot> _OptSlots;
    std::vector<std::vector<std::string>> _OptHeldLines;
    std::vector<std::string> _OptHeld;
    int32_t _OptFirst = 0;
    std::optional<int32_t> _OptHovered;
    std::vector<MCText> _OptTexts;
    std::vector<MCBox> _OptBoxes;
    /// <summary>The chat's scroll rail: its 1998 tile repeated down the bar (RmlUi would scale a decorator's tile).</summary>
    std::vector<MCBox> _Rail;
    bool _ChatBlink = false;
    size_t _ChatSeen = 0;
    std::vector<MCRun> _ChatRuns;
    std::optional<std::pair<size_t, size_t>> _ChatFrom;
    bool _TeamChat = false;
    /// <summary>
    /// The chat box's line (in the chat's bytes) and its rows; whether it was ever typed in (its caret starts a pixel
    /// right of where it stands once emptied). The box with the keys, since when, and its blink's ticks so far; the RP
    /// box's figure; whether each caret shows (the chat's stays as it was when the keys move away, as release 12's did).
    /// </summary>
    std::string _Typed;
    bool _TypedIn = false;
    std::vector<MCRun> _SayRuns;
    std::string _FocusedId;
    std::string _PointsTyped;
    uint32_t _FocusFrom = 0;
    uint32_t _Ticks = 0;
    bool _ChatCaret = false;
    bool _PointsCaret = false;
    bool _ChatCaretOn = false;
    int _ChatCaretX = 0;
    int _ChatCaretY = 0;
    bool _PointsCaretOn = false;
    int _PointsCaretX = 0;
    std::vector<MCName> _Pool;
    std::vector<MCName> _Slots1;
    std::vector<MCName> _Slots2;
    std::string _Mission;
    std::string _Map;
    std::string _Time;
    std::string _MapPicture;
    std::vector<std::string> _Description;
    std::string _Points1;
    std::string _Points2;
    std::string _Each1;
    std::string _Each2;
    int _Tech1 = 0;
    int _Tech2 = 1;
    /// <summary>A team's I.S. toggle drawn over its CLAN one (the one clicked last is in front; CLAN at first).</summary>
    std::array<bool, 2> _IsOnTop = {false, false};
    bool _LoadMapOn = false;
    bool _BeginOn = false;
    std::string _Waits;
    int _WaitsLeft = 0;
    std::string _Update;
    int _UpdateLeft = 0;
};
