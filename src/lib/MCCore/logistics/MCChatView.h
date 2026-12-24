#pragma once

// Port-only (SPEC-menus.md's stage 4, the room's chat; stage 8's briefing views it too): the chat (logistics/MCLogChat)
// as the remade screens show it, and what they say to it. Each line with its sayer's name in their colour (the chat's
// SMUTI colour codes read), the game's own lines (a join, a leave, the code, and its sentences a player's game sends) grey, a line to a team marked; what's typed
// sent as the 1998 chat box (MCLogChatInput) sent it; whether a line came that the player hasn't seen.

#include "logistics/MCLogChat.h"

#include <cstdint>
#include <optional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

enum class MCChatKind : uint8_t;
class MCRmlModel;

/// <summary>The chat's lines in a remade screen's model, and its say.</summary>
class MCChatView
{
public:
    /// <summary>The sayer of a line from a player no longer in the session (OB-162).</summary>
    static constexpr std::string_view UnknownSender = "?";

    /// <summary>A line as a remade screen binds it.</summary>
    struct MCLine
    {
        /// <summary>The game's own line, no player's.</summary>
        bool Game = false;
        std::string Name;
        /// <summary>The name's colour class (the look's, <see cref="ColourOf"/>); grey for the game's lines.</summary>
        std::string Colour;
        std::string Text;
        /// <summary>Said to the sayer's team.</summary>
        bool Team = false;

        bool operator==(const MCLine&) const = default;
    };

    /// <summary>The lines put in <paramref name="model"/> as the list <paramref name="name"/> (game, name, colour, text, team).</summary>
    void Bind(MCRmlModel& model, std::string name);

    /// <summary>
    /// Port-only (hotfix 0.8.1): the chat's last <paramref name="count"/> lines put in <paramref name="model"/> as the
    /// list <paramref name="name"/> too (BRIEFING's strip, under its two lines), so a strip never makes the whole history.
    /// </summary>
    void BindLast(MCRmlModel& model, std::string name, size_t count);

    /// <summary>The chat's lines read again when it has new ones, <paramref name="model"/> told when they changed.</summary>
    void Show(MCRmlModel& model);

    /// <summary>The lines read afresh at the next <see cref="Show"/> (the screen shown again).</summary>
    void Forget();

    /// <summary>
    /// Port-only (the WIP 15 review): whether another match started since this view last asked, or another room was
    /// joined or hosted (MCLogChat::Match); true at the first ask. A screen's box for the chat's lines empties then, its
    /// TEAM with it (the line was for those players, its TEAM that match's), not each time the screen shows.
    /// </summary>
    bool NewMatch();

    /// <summary>
    /// Port fix (Redux HD): whether the line in this view's box, <paramref name="typed"/> with TEAM on
    /// (<paramref name="toTeam"/>), was for a team its player has left since (taken off it, or put on the other): the one
    /// they were shown on when last asked. True once. Asked each frame and as Enter sends the line. The box and its TEAM
    /// empty then, as at a match's start (<see cref="NewMatch"/>): the words were for that team, and Enter said them to
    /// everyone, or to the other one.
    /// </summary>
    bool TeamLeft(bool typed, bool toTeam);

    const std::vector<MCLine>& Lines() const { return _Lines; }

    /// <summary>The chat's lines as a remade screen shows them, oldest first.</summary>
    static std::vector<MCLine> Read(const MCLogChat& chat);

    /// <summary>
    /// Port-only (Redux HD): one line of the chat, as a remade screen shows it: a player's "%fc&lt;colour&gt;name:
    /// %fc&lt;colour&gt;text", its sayer as the session names them, one of MCO's room's, or the game's own (by the kind
    /// its sender's game marked it, else by its text).
    /// </summary>
    static MCLine ReadLine(const MCLogChat::HistoryLine& line);

    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest): a game's notice sent as its player's line, as the game's own sentence in
    /// the chat's 1998 bytes, as <see cref="ReadLine"/> shows it: "%fc1FALCON: %fc6is now the server." as "FALCON is now
    /// the server.", "%fc1FALCON: %fc6ANN has left the game." as "ANN has left the game."; none for any other line.
    /// </summary>
    static std::optional<std::string> NoticeBytes(std::string_view text, const std::optional<std::string>& sender,
                                                  std::optional<MCChatKind> kind);

    /// <summary>
    /// Port-only (Redux HD): <paramref name="line"/>'s bytes as CLASSIC's chats draw them: a game's notice as its own
    /// sentence (<see cref="NoticeBytes"/>), the name of a sayer the room hasn't numbered in grey, as the remade chat's.
    /// </summary>
    static std::string ClassicBytes(const MCLogChat::HistoryLine& line);

    /// <summary>A player's name's colour class (the look's), by the player's number as the chat's colours go; grey for none.</summary>
    static std::string ColourOf(int32_t playerNumber);

    /// <summary>
    /// Port fix (Redux HD): whether what the player says now is heard: not until the room has numbered this game, a moment
    /// after it's in (a launcher's game lets go of what it says to everyone before: MCSessionManager::SendMessageToGroup);
    /// nor to the team (<paramref name="toTeam"/>) from a player nobody else is on the team of. Enter leaves the line in
    /// its box meanwhile, never shown as said.
    /// </summary>
    static bool CanSay(bool toTeam);

    /// <summary>A line the player said (<see cref="Say"/>).</summary>
    struct MCSaid
    {
        /// <summary>As the session got it, in UTF-8.</summary>
        std::string Text;
        /// <summary>It went to the player's team; to everyone otherwise.</summary>
        bool ToTeam = false;
    };

    /// <summary>
    /// What's typed (<paramref name="text"/>, UTF-8) said to all or to the player's team, as the 1998 chat box said it:
    /// sent to the room, and put in the chat. Nothing without a game, or when nothing typed is the box's. Port-only
    /// (Redux HD): the line as it went, none when nothing was said. It stays in the session: only the ready room's says
    /// it in an MCO room too (MCRoomScreen::Say). Port fix (Redux HD): a player with nobody else on their team says
    /// nothing to it (<see cref="CanSay"/>).
    /// </summary>
    static std::optional<MCSaid> Say(std::string_view text, bool toTeam);

    /// <summary>
    /// What's typed (UTF-8) as the 1998 chat box sends it: its characters (printable ASCII, and 0xbf-0xfd: the code
    /// points they are) one byte each, '%' (the chat formatter's code) and anything else left out, at most the chat's
    /// MaxLength, a full line cut at its last whole word. Port-only (Redux HD): each emoji as short text (":)",
    /// "(thumbs up)"; "(emoji)" for another), its skin tone, joined parts or flag's two letters no extra mark, apart
    /// from the words beside it and whole or not at all.
    /// </summary>
    static std::string AsChatBytes(std::string_view typed);
    /// <summary>
    /// A player's name in the chat's 1998 bytes for the game's notices: as AsChatBytes, and a '%' kept as the chat
    /// formatter's "%%" (the WIP 16 review: Ace% showed as Ace), not taken for a code; Port fix: its Windows-1252
    /// characters past the 1998 box's kept (™ 0x99, € ’ ©: the 1998 fonts draw them), as the 1998 game's names held them.
    /// </summary>
    static std::string AsNameBytes(std::string_view name);
    /// <summary>
    /// <paramref name="name"/> in capitals in the chat's 1998 bytes (AsNameBytes), put in capitals while UTF-8: in the
    /// bytes an accented letter before a ™ looks like a UTF-8 sequence to MCUpperText ("RENé™"). An emoji's words too.
    /// </summary>
    static std::string AsUpperNameBytes(std::string_view name);

    /// <summary>
    /// A line's bytes as the chat holds them, in UTF-8 for the remade screens (0xa0-0xff the code points; 0x80-0x9f a
    /// name's Windows-1252 characters, 0x99 ™).
    /// </summary>
    static std::string AsUtf8(std::string_view bytes);

    /// <summary>
    /// Port-only (Redux HD): whether <paramref name="text"/> (the chat's bytes, no colour codes) said as a player's line is
    /// the game's own sentence ("FALCON: Falcon has entered the mission."): as its sender's game marked it
    /// (<paramref name="kind"/>), so a player who types one is shown saying it; a line unmarked (an earlier build's,
    /// 1998's) by its text.
    /// </summary>
    static bool IsNotice(std::string_view text, std::optional<MCChatKind> kind);

    /// <summary>
    /// Whether a match's chat has a line the player hasn't seen: one came while the chat wasn't open, and it hasn't been
    /// opened since (1998's CHAT button blinked on the briefing, PURCHASING and the 'MECH BAY while it had).
    /// </summary>
    static bool Unread();

    /// <summary>
    /// The unseen mark set (a line came with the chat closed) or cleared (the chat opened; logistics started, or left
    /// for the main menu).
    /// </summary>
    static void SetUnread(bool unread);

private:
    /// <summary><paramref name="typed"/> in the chat's 1998 bytes; a <paramref name="name"/>'s '%' kept as "%%".</summary>
    static std::string ChatBytesOf(std::string_view typed, bool name);
    std::string _Name;
    std::vector<MCLine> _Lines;
    /// <summary>Port-only (hotfix 0.8.1): the last lines' list (<see cref="BindLast"/>): its name, its lines, how many.</summary>
    std::string _LastName;
    std::vector<MCLine> _Last;
    size_t _LastCount = 0;
    /// <summary>The chat as last read (MCLogChat::Version); none to read it afresh.</summary>
    std::optional<uint64_t> _Seen;
    /// <summary>The match when <see cref="NewMatch"/> last asked (MCLogChat::Match); none before.</summary>
    std::optional<uint64_t> _Match;
    /// <summary>
    /// The player's team when <see cref="TeamLeft"/> last asked (MCMultiPlayer::ChatTeam), whom TEAM picked since means; 0
    /// for one on none, or alone on it.
    /// </summary>
    int8_t _TeamFor = 0;
};
