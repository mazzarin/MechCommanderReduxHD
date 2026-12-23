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

    /// <summary>The "to team only" toggle.</summary>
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

    /// <summary>The entry line under the incoming lines.</summary>
    MCGuiHandle<MCGuiChatInput> ChatInput;

    /// <summary>Port: a line as the chat formatter takes it (with its colour codes), and its height.</summary>
    struct ChatLine
    {
        /// <summary>The formatted line.</summary>
        std::string Text;
        /// <summary>Its height as the formatter lays it out.</summary>
        int32_t Height = 0;
    };

    /// <summary>
    /// Port: the last lines of <paramref name="chat"/> kept as the window shows them (<see cref="ShownLines"/>), read
    /// again only once it has changed.
    /// </summary>
    void Read(const MCLogChat& chat);
    /// <summary>
    /// Port: the lines (partly) on show, oldest first: the multiplayer game's chat's last, as it stands now; the last read
    /// (<see cref="Read"/>) without one.
    /// </summary>
    const std::vector<ChatLine>& ShownLines();

private:
    std::vector<ChatLine> _Lines;
    /// <summary>The chat as last read (MCLogChat::Version); none before.</summary>
    std::optional<uint64_t> _Seen;
};

/// <summary>Set to swallow the next Enter in the chat line (by the interface, when Enter opens the chat).</summary>
extern bool FirstReturn;
