#include "stdafx.h"
#include "main/MCMissionGlobals.h"
#include "gui/MCGuiChatWindow.h"
#include "gui/MCGuiButton.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCClassicWords.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicTokens.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

#include <optional>

bool FirstReturn = false;

namespace
{
    /// <summary>The caret blink timer's id.</summary>
    constexpr int32_t BlinkTimer = 0;
    /// <summary>The <see cref="MCGuiEventType::Focus"/> data for a gained focus, and a lost one.</summary>
    constexpr int32_t FocusGained = 7;
    constexpr int32_t FocusLost = 8;
    /// <summary>The scan code of Alt.</summary>
    constexpr int16_t AltScanCode = 0x38;
    /// <summary>Where the text starts, past the team button.</summary>
    constexpr int32_t TextX = 0x14;
    /// <summary>The text colour (the chat formatter's %fc) of a message to all, and of the game's own lines.</summary>
    constexpr int32_t ToAllColor = 6;

    /// <summary>Whether <paramref name="key"/> can be typed into a chat line ('%' is the chat formatter's code character).</summary>
    bool IsChatCharacter(uint8_t key)
    {
        return ((key > 0x1f && key < 0x7f) || (key > 0xbe && key < 0xfe)) && key != '%';
    }
}

auto ScenarioChatCallback(MCFidpMessage& message) -> void
{
    if (BattleOpen())
    {
        TacticalInterface()->ReceiveChat(message.FromID, message.Bytes());
    }
}

// MCGuiChatInput

MCGuiChatInput::~MCGuiChatInput() = default;

auto MCGuiChatInput::Init(int32_t xPos, int32_t yPos, int32_t width, int32_t height, std::string_view newText)
    -> int32_t
{
    int32_t result = MCGuiObject::Init(xPos, yPos, width, height, {});
    Assert(result == 0, static_cast<uint32_t>(result), " Couldn't init chatsend window");

    TeamButton = CreateChild<MCGuiToolButton>(
        [](MCGuiToolButton& made)
        {
            const int32_t buttonResult = made.Init(1, 1, 0xc, 0x1a, {});
            made.Framed = false;
            Assert(buttonResult == 0, static_cast<uint32_t>(buttonResult),
                   " Couldn't init team button for chatsend window");
            made.SetDownPicture("mfdsbg00.tga");
            made.SetUpPicture("mfdsbh00.tga");
            made.SetGrayPicture("mfdsbn00.tga");
            made.Pushed = false;
        });

    CursorX = 0x15;

    if (!newText.empty())
    {
        Text = newText.substr(0, MaxLength);
    }

    InputFont = WhiteFont;
    BackgroundColor = 0x10;
    // Port: the original drew the line here, which also restarted the caret's blink (see Draw).
    CursorVisible = true;
    return 0;
}

auto MCGuiChatInput::ShowCaret() -> void
{
    // Clear draws the caret (see Draw).
    CursorVisible = false;
    GuiSystem().RemoveTimer(*this, BlinkTimer);
    GuiSystem().AddTimer(weak_from_this(), BlinkTimer, static_cast<int32_t>(MCPort::CaretBlinkTime()), 0, 0, false);
}

auto MCGuiChatInput::Draw() -> void
{
    {
        // Port-only (Redux HD): in CLASSIC's battle, the typed line and its caret drawn by MCClassicWords in 1998's
        // letters (the briefing chat's, the user's, 9 Dec), cut at the line's box, the briefing box's 3 pixels under its
        // top (MCClassicTokens::ChatBox); the caret a line where 1998 drew it, as low.
        std::optional<MCClassicWords::MCClip> clip;
        std::optional<MCClassicWords::MCOldLetters> letters;

        if (MCClassicWords::Catching())
        {
            clip.emplace(GlobalX(), GlobalY(), Width(), Height());
            letters.emplace();
        }

        DrawAndCheck(0);

        if (clip.has_value())
        {
            if (!CursorVisible)
            {
                MCClassicWords::TakeCaret(GlobalX() + CursorX, GlobalY() + CursorY + MCClassicTokens::ChatBox::CaretTop,
                                          InputFont->Height() + MCClassicTokens::ChatBox::RowGap + 1);
            }
        }
        else
        {
            // Port: the caret, which the original drew into the picture in Display (a vertical line a text line
            // high; in the background colour while CursorVisible, so it blinks).
            const int32_t bottom = InputFont->Height() + 3 + CursorY;
            VfxLineDraw(DisplayPort->Frame(), CursorX, CursorY, CursorX, bottom, CursorVisible ? 0x10 : 0x1f);
        }
    }

    MCGuiObject::Draw();
}

auto MCGuiChatInput::DrawAndCheck(int32_t maxLines) -> bool
{
    // Port: drawing the whole line (maxLines 0) also set CursorVisible, restarting the caret's blink. The line is
    // drawn every frame now, so the places that redrew it after an edit set it themselves.
    const bool draw = maxLines == 0;

    if (draw)
    {
        VfxPaneWipe(DisplayPort->Frame(), BackgroundColor);
    }

    int32_t extraLines = 0;
    // A piece of the line at (TextX, lineY): handed to CLASSIC's words, or written into the picture.
    const auto write = [this](int32_t lineY, std::string_view piece)
    {
        if (!MCClassicWords::Take(*InputFont, piece, GlobalX() + TextX, GlobalY() + lineY))
        {
            InputFont->WriteString(DisplayPort->Frame(), TextX, lineY, piece);
        }
    };

    if (!Text.empty())
    {
        // The first line leaves room for the team button; the next ones break at spaces.
        std::string_view line = Text;
        // Port-only: CLASSIC's rows the briefing box's 3 under its top (1998's 1 sat on its edge).
        int32_t lineY = MCClassicWords::Catching() ? MCClassicTokens::ChatBox::TextTop : 1;
        int32_t fits = InputFont->CharactersToWidth(line, Width() - 0x18, false);

        while (fits > 0 && std::cmp_less(fits, line.size()) && (draw || extraLines < maxLines))
        {
            if (draw)
            {
                write(lineY, line.substr(0, static_cast<size_t>(fits)));
            }

            line.remove_prefix(static_cast<size_t>(fits));
            fits = InputFont->CharactersToWidth(line, Width() - TextX, true);

            // Port-only (the user's, 9 Dec): a word longer than a row broken where the row ends (the original's ran on
            // past the box, so a third row was never refused).
            if (fits <= 0)
            {
                fits = InputFont->CharactersToWidth(line, Width() - TextX, false);
            }

            lineY += 3 + InputFont->Height();
            extraLines++;
        }

        if (draw)
        {
            write(lineY, line);
        }
    }

    return extraLines < maxLines;
}

auto MCGuiChatInput::HandleEvent(MCGuiEvent& event) -> void
{
    switch (event.Type)
    {
        case MCGuiEventType::LeftButtonDown:
        {
            if (Scenario() != nullptr && EventsToMissionResultsScreen == 0 && GameAsked == 0)
            {
                GuiSystem().SetText(weak_from_this());
            }
            break;
        }
        case MCGuiEventType::KeyUp:
        case MCGuiEventType::KeyDown:
        {
            // Alt combinations go to the game interface.
            if (event.AltKey != 0 || event.ScanCode == AltScanCode)
            {
                TacticalInterface()->HandleEvent(event);
            }
            break;
        }
        case MCGuiEventType::Character:
        {
            if (!GuiSystem().HasText(*this) || EventsToMissionResultsScreen != 0)
            {
                break;
            }

            const uint8_t key = event.Key;

            if (key == '\b')
            {
                if (!Text.empty())
                {
                    Text.pop_back();
                    SetCursorPos(static_cast<int32_t>(Text.size()));
                    ShowCaret();
                }
            }
            else if (key == '\r')
            {
                if (FirstReturn)
                {
                    FirstReturn = false;
                    break;
                }

                TacticalInterface()->SayInChat(Text, TeamButton->Pushed);

                Text.clear();
                SetCursorPos(0);
                GuiSystem().ReleaseText();
                CursorVisible = true;
            }
            else if (Text.size() < MaxLength && IsChatCharacter(key))
            {
                Text.push_back(static_cast<char>(key));

                if (DrawAndCheck(2))
                {
                    SetCursorPos(static_cast<int32_t>(Text.size()));
                    ShowCaret();
                }
                else
                {
                    // A third line: take it back.
                    Text.pop_back();
                }
            }
            break;
        }

        case MCGuiEventType::Timer:
        {
            if (event.Data == BlinkTimer)
            {
                CursorVisible = !CursorVisible;
            }
            break;
        }
        case MCGuiEventType::Focus:
        {
            if (event.Data == FocusGained)
            {
                ShowCaret();
            }
            else if (event.Data == FocusLost)
            {
                GuiSystem().RemoveTimer(*this, BlinkTimer);
                CursorVisible = true;
            }
            break;
        }
        default:
            break;
    }

    MCGuiObject::HandleEvent(event);
}

auto MCGuiChatInput::SetCursorPos(int32_t pos) -> void
{
    std::string_view line = std::string_view(Text).substr(0, static_cast<size_t>(pos));
    CursorX = TextX;
    CursorY = 0;

    if (!line.empty())
    {
        // The line the caret is on (the wrapping as DrawAndCheck's, but without word breaks).
        int32_t fits = InputFont->CharactersToWidth(line, Width() - 0x18, false);

        while (fits > 0 && std::cmp_less(fits, line.size()))
        {
            line.remove_prefix(static_cast<size_t>(fits));
            fits = InputFont->CharactersToWidth(line, Width() - TextX, false);
            CursorY += InputFont->Height() + 3;
        }

        CursorX = InputFont->Width(line) + TextX + 1;
    }
}

// MCGuiChatWindow

auto MCGuiChatWindow::Init(int32_t xPos, int32_t yPos, int32_t width, int32_t height, std::string_view name) -> int32_t
{
    int32_t result = MCGuiObject::Init(xPos, yPos, width, height, name);

    if (result != 0)
    {
        return result;
    }

    VfxPaneWipe(Port().Frame(), 0x10);
    auto input = TryCreateChild<MCGuiChatInput>([&](MCGuiChatInput& made)
                                                { return made.Init(0, height + 4, Width(), 0x1c, {}); });

    if (!input)
    {
        return input.error();
    }

    ChatInput = *input;
    ChatInput->ShowGuiWindow(true);
    // The original drew the input line here, restarting its caret's blink.
    ChatInput->CursorVisible = true;
    return 0;
}

auto MCGuiChatWindow::NetworkLine(uint32_t fromID, std::span<const uint8_t> data) -> std::string
{
    // The message's team flag at byte 8, the text from byte 9 to its NUL.
    const std::string_view text(reinterpret_cast<const char*>(data.data()) + 9, data.size() - 9);
    return PlayerLine(fromID, text, data[8] != 0 ? 6 : 4);
}

auto MCGuiChatWindow::PlayerLine(uint32_t playerId, std::string_view text, int32_t color) -> std::string
{
    std::string name = "?";
    int32_t playerNumber = 0;

    // Port fix: a sender no longer in the session shows as "?" in player 0's colour, as OB-162 has it in the lobby's
    // chat (the original read its name and number through null). Port-only (Redux HD): the name boxes take any letter
    // (UTF-8); the name drawn in the 1998 font's bytes, as the lobby's chat holds it (MCChatView::AsChatBytes).
    if (const auto player = playerId != 0 ? MultiPlayer()->SessionManager->GetPlayer(playerId) : nullptr;
        player != nullptr)
    {
        name = MCChatView::AsChatBytes(player->Name);
        playerNumber = player->PlayerNumber;
    }

    if (color == -1)
    {
        color = ToAllColor;
    }

    text = text.substr(0, text.find('\0'));
    return std::format("%fc{}{}: %fc{}{}", PlayerColor[static_cast<size_t>(playerNumber)], name, color, text);
}

auto MCGuiChatWindow::NoticeLine(std::string_view text) -> std::string
{
    return std::format("%fc{}{}", ToAllColor, text.substr(0, text.find('\0')));
}

auto MCGuiChatWindow::HistoryWidth() -> int32_t
{
    // Port-only: the lines wrap short of the box's left inset (CLASSIC's, where Draw puts them in by it).
    return Port().Width() - MCClassicTokens::Campaign::ChatInset;
}

auto MCGuiChatWindow::AddLine(std::string line) -> void
{
    // The original scrolled its picture up by the new text's height, wiped the bottom and wrote the text there; the
    // line is kept and Draw shows the lines that way. Lines scrolled wholly off the top are dropped.
    MCSmuti& formatter = GuiSystem().TextFormatter;
    const int32_t textHeight = formatter.Process(line, std::nullopt, HistoryWidth(), 0);
    ChatLines.push_back(ChatLine{std::move(line), textHeight});
    int32_t below = 0;

    for (size_t i = ChatLines.size(); i > 0; i--)
    {
        below += ChatLines[i - 1].Height;

        if (below > Port().Height())
        {
            ChatLines.erase(ChatLines.begin(), ChatLines.begin() + static_cast<std::ptrdiff_t>(i - 1));
            break;
        }
    }
}

auto MCGuiChatWindow::Draw() -> void
{
    // The picture was wiped to 0x10 at init, and every scroll wiped the rows it uncovered.
    VfxPaneWipe(Port().Frame(), 0x10);
    MCSmuti& formatter = GuiSystem().TextFormatter;
    // Each line lies above the ones after it; the newest ends a row above the bottom.
    int32_t lineY = Port().Height() - 1;

    for (const ChatLine& chatLine : ChatLines)
    {
        lineY -= chatLine.Height;
    }

    {
        // Port-only (Redux HD): in CLASSIC's battle, the lines drawn by MCClassicWords in 1998's letters, the briefing
        // history's inset in from the box's left (MCClassicTokens::Campaign::ChatInset), cut at the box as the lines
        // scrolled off its top were.
        std::optional<MCClassicWords::MCClip> clip;
        std::optional<MCClassicWords::MCOldLetters> letters;

        if (MCClassicWords::Catching())
        {
            clip.emplace(GlobalX(), GlobalY(), Width(), Height());
            letters.emplace();
            formatter.TakeAt =
                MCSmuti::MCScreenPoint{.X = GlobalX() + MCClassicTokens::Campaign::ChatInset, .Y = GlobalY()};
        }

        for (const ChatLine& chatLine : ChatLines)
        {
            formatter.Process(chatLine.Text, Port(), HistoryWidth(), lineY);
            lineY += chatLine.Height;
        }

        formatter.TakeAt.reset();
    }

    MCGuiObject::Draw();
}
