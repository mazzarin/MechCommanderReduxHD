#pragma once

#include "gui/MCGuiObject.h"
#include "gui/MCGuiRef.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class MCGuiFont;
class MCGuiToolButton;
class MCLogChat;

/// <summary>The multiplayer chat entry line: a team toggle button and the text being typed (at most three lines).</summary>
/// <remarks>Original source: <c>gui\atextbox.cpp</c> (<c>aChatInput</c>).</remarks>
class MCGuiChatInput : public MCGuiObject
{
public:
    /// <summary>
    /// The most characters a chat line holds: the original's buffer, which the other players' chat lines are read
    /// into as well.
    /// </summary>
    static constexpr size_t MaxLength = 0xff;

    ~MCGuiChatInput() override;

    /// <summary>Like the base's init; makes the team button; the white font; back colour 0x10.</summary>
    int32_t Init(int32_t xPos, int32_t yPos, int32_t width, int32_t height, std::string_view text) override;
    /// <summary>The text wrapped over its lines, and the caret.</summary>
    void Draw() override;
    /// <summary>Port: draws itself each frame from its text, caret and blink state.</summary>
    bool DrawsLive() override { return true; }
    /// <summary>Typing, editing keys, and Enter (sends the line to the chat window).</summary>
    void HandleEvent(MCGuiEvent& event) override;
    /// <summary>Port-only (Redux HD): an emoji typed, said as its words, as the other chat boxes say it.</summary>
    bool TakeText(std::string_view text) override;

    /// <summary>
    /// With <paramref name="maxLines"/> 0, draws the text wrapped over lines (the first leaves room for the team
    /// button); otherwise only counts its wrapped lines, up to <paramref name="maxLines"/> past the first.
    /// </summary>
    /// <returns>Whether the text needs fewer than <paramref name="maxLines"/> extra lines.</returns>
    bool DrawAndCheck(int32_t maxLines);
    /// <summary>Places the caret after the first <paramref name="pos"/> characters.</summary>
    void SetCursorPos(int32_t pos);
    /// <summary>
    /// Port fix: the caret shown now and its blink started again from there, on a click into the line and a letter
    /// typed or taken back (the original hid it, so a click showed no caret until the blink's first turn, half a second
    /// on).
    /// </summary>
    void ShowCaret();

    /// <summary>The "to team only" toggle: in and out with the match's chat (MCLogChat::ToTeam).</summary>
    MCGuiHandle<MCGuiToolButton> TeamButton;
    /// <summary>The text typed, as the line is sent (MCChatView::AsChatBytes); the caret is at its end.</summary>
    std::string Text;
    /// <summary>The caret's x (0x15 by init), set by <see cref="SetCursorPos"/>.</summary>
    int32_t CursorX = 0;
    /// <summary>The caret's top y.</summary>
    int32_t CursorY = 0;
    /// <summary>The caret's blink phase: set draws it in colour 0x10, clear in 0x1f.</summary>
    bool CursorVisible = false;
    /// <summary>The text's font (the white one).</summary>
    std::shared_ptr<MCGuiFont> InputFont;

private:
    /// <summary>
    /// Port fix (Redux HD): TEAM pressed in stays in while someone else is on the player's team to read it; as the last of
    /// them leaves it comes out, a line half typed for them gone with it.
    /// </summary>
    void FollowTeam();
    /// <summary>The line emptied, the caret at its start.</summary>
    void Empty();
    /// <summary>
    /// Adds <paramref name="text"/> (UTF-8) to the line's end, unless the chat takes none of it or a third row would
    /// start.
    /// </summary>
    void Add(std::string_view text);
    /// <summary>Takes the line's last character, or an emoji's words whole, back.</summary>
    void TakeBack();
    /// <summary>The caret at the line's end, shown.</summary>
    void EndCaret();

    /// <summary>Port-only (Redux HD): the line as it was typed (UTF-8), which <see cref="Text"/> is made from.</summary>
    std::string _Typed;
};

/// <summary>The in-game chat window: the incoming lines and the <see cref="MCGuiChatInput"/> under them.</summary>
/// <remarks>Original source: <c>gui\atextbox.cpp</c> (<c>aChatWindow</c>).</remarks>
class MCGuiChatWindow : public MCGuiObject
{
public:
    int32_t Init(int32_t xPos, int32_t yPos, int32_t width, int32_t height, std::string_view name) override;

    /// <summary>
    /// Port-only (Redux HD): the line of <paramref name="text"/> as the game's own, without a sender, in a message to
    /// all's colour (a mission script's print, which the original showed as from "?").
    /// </summary>
    static std::string NoticeLine(std::string_view text);

    /// <summary>
    /// Port: draws the lines from the bottom up, each above the next. (The original scrolled its picture up by a
    /// new line's height and drew the line at the bottom; the lines are kept instead.)
    /// </summary>
    void Draw() override;
    /// <summary>Port: draws itself each frame from its lines.</summary>
    bool DrawsLive() override { return true; }

    /// <summary>
    /// Port-only (Redux HD; a player's report, 23 Dec: 1998's showed only the last lines): the wheel over it scrolls
    /// through the match's lines, a line of text a notch, as the room's CHAT.
    /// </summary>
    bool MouseWheel(int32_t steps, int32_t xPos, int32_t yPos) override;
    void ShowGuiWindow(bool show) override;
    /// <summary>Port-only (Redux HD): a finger on the lines (the battle's mouse, its left button held) moves them with it.</summary>
    void HandleEvent(MCGuiEvent& event) override;
    /// <summary>
    /// Port-only (Redux HD): <paramref name="rows"/> of the window's pixel rows further back (toward the older lines;
    /// negative: the newer), as far as there are lines; back at the newest, it follows them as they come.
    /// </summary>
    void ScrollBack(int32_t rows);
    /// <summary>Port-only (Redux HD): <paramref name="pages"/> windows of lines further back, a line kept in sight.</summary>
    void PageBack(int32_t pages);
    /// <summary>Port-only (Redux HD): the newest lines shown, and followed as more come.</summary>
    void ShowNewest();

    /// <summary>
    /// Port-only (Redux HD): the wheel pressed over the lines and the mouse moved away scrolls them until it's let go, as
    /// CLASSIC's lists in the menus (ui/MCRmlDrawnScroll.h); each frame's, and at once as the wheel comes up. It holds
    /// the mouse meanwhile, as a finger's drag does: the battle under it takes no click and no turn of the wheel.
    /// </summary>
    void FollowPressedWheel();

    /// <summary>The entry line under the incoming lines.</summary>
    MCGuiHandle<MCGuiChatInput> ChatInput;

    /// <summary>Port: a line as the chat formatter takes it (with its colour codes), and its height.</summary>
    struct ChatLine
    {
        /// <summary>The formatted line.</summary>
        std::string Text;
        /// <summary>Its height as the formatter lays it out.</summary>
        int32_t Height = 0;
        /// <summary>Port-only (Redux HD): which of the chat's lines it is (MCLogChat::HistoryLine::Id).</summary>
        uint64_t Id = 0;
    };

    /// <summary>
    /// Port: the lines of <paramref name="chat"/> kept as the window shows them (<see cref="ShownLines"/>), the new ones
    /// read once it has changed. Scrolled back, the lines on show stay where they are as new ones come below them.
    /// </summary>
    void Read(const MCLogChat& chat);
    /// <summary>
    /// Port: the lines (partly) on show, oldest first: the multiplayer game's chat's, as it stands now; the last read's
    /// (<see cref="Read"/>) without one.
    /// </summary>
    const std::vector<ChatLine>& ShownLines();

private:
    /// <summary>The lines on show (<see cref="_Shown"/>) and where the first starts, from how far back it's scrolled.</summary>
    void PlaceLines();
    /// <summary>The wheel's hold on the lines over, if they have it.</summary>
    void EndPressedWheel();

    /// <summary>Every line the chat keeps, oldest first.</summary>
    std::vector<ChatLine> _Lines;
    std::vector<ChatLine> _Shown;
    /// <summary>The first shown line's top.</summary>
    int32_t _ShownTop = 0;
    /// <summary>How far back from the newest line it's scrolled, in pixel rows; 0 follows it.</summary>
    int32_t _Back = 0;
    /// <summary>The chat as last read (MCLogChat's Version and Match); none before.</summary>
    std::optional<uint64_t> _Seen;
    std::optional<uint64_t> _Match;
    /// <summary>Where a finger on the lines was last.</summary>
    int32_t _FingerY = 0;
    /// <summary>Whether the wheel was down last frame; where it was pressed over the lines, and the part of a row over.</summary>
    bool _WheelDown = false;
    std::optional<int32_t> _WheelFrom;
    float _WheelRows = 0.0f;
};

/// <summary>Set to swallow the next Enter in the chat line (by the interface, when Enter opens the chat).</summary>
extern bool FirstReturn;
