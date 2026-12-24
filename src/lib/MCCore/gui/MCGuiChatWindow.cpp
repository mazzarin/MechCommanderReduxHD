#include "stdafx.h"
#include "main/MCMissionGlobals.h"
#include "gui/MCGuiChatWindow.h"
#include "gui/MCGuiButton.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCRoomModel.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCInput.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "ui/MCRmlDrawnScroll.h"
#include "vfx/MCVfxFunctions.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <ranges>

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
    /// <summary>The scan codes of Page Up and Page Down (not the number pad's, which type digits).</summary>
    constexpr int16_t PageUpScanCode = 0x149;
    constexpr int16_t PageDownScanCode = 0x151;
    /// <summary>Where the text starts, past the team button.</summary>
    constexpr int32_t TextX = 0x14;
    /// <summary>The typed line's caret's colour, the palette's white.</summary>
    constexpr int32_t CaretColor = 0x1f;

    /// <summary>Whether <paramref name="byte"/> goes on with a UTF-8 character begun before it.</summary>
    bool ContinuesUtf8(char byte)
    {
        return (static_cast<uint8_t>(byte) & 0xc0) == 0x80;
    }

    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest): <paramref name="line"/> as the window draws it: a game's notice sent as
    /// its player's line as the game's own notices are ("MAZZARIN2 is now the server."), as the deck shows it. Port-only
    /// (Redux HD): so is a line from the room without a colour ("Ann is back."), which the battle's chat never had: it
    /// would take the colour of the line before it.
    /// </summary>
    std::string DrawnText(const MCLogChat::HistoryLine& line)
    {
        const std::string text = MCChatView::ClassicBytes(line);
        return text.starts_with(MCLogChat::ColourCode) ? text : MCGuiChatWindow::NoticeLine(text);
    }

    /// <summary>The window <paramref name="input"/> is the typed line of.</summary>
    MCGuiChatWindow& ChatOf(MCGuiChatInput& input)
    {
        return static_cast<MCGuiChatWindow&>(*input.ParentObject());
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
            const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
            made.Pushed = game != nullptr && game->Chat.ToTeam;
        });

    CursorX = 0x15;

    if (!newText.empty())
    {
        Text = newText.substr(0, MaxLength);
        _Typed = MCChatView::AsUtf8(Text);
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

auto MCGuiChatInput::FollowTeam() -> void
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr)
    {
        return;
    }

    const bool pressed = TeamButton->Pushed;
    TeamButton->Pushed = pressed && game->ChatTeam() != MCRoomModel::NoTeam;

    // (Just pressed with nobody to read it, the line is one for all.)
    if (std::exchange(game->Chat.ToTeam, TeamButton->Pushed) && pressed && !TeamButton->Pushed)
    {
        Empty();
    }
}

auto MCGuiChatInput::Empty() -> void
{
    Text.clear();
    _Typed.clear();
    SetCursorPos(0);
}

auto MCGuiChatInput::Draw() -> void
{
    FollowTeam();
    DrawAndCheck(0);

    // Port: the caret, which the original drew into the picture in Display (a vertical line a text line high; it blinks:
    // none while CursorVisible). Port-only (the user's, 9 Dec): as low as the briefing chat's (MCClassicTokens::ChatBox).
    if (!CursorVisible)
    {
        const int32_t top = CursorY + MCClassicTokens::ChatBox::CaretTop;
        const int32_t bottom = top + InputFont->Height() + MCClassicTokens::ChatBox::RowGap;
        VfxLineDraw(DisplayPort->Frame(), CursorX, top, CursorX, bottom, CaretColor);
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
    const auto write = [this](int32_t lineY, std::string_view piece)
    { InputFont->WriteString(DisplayPort->Frame(), TextX, lineY, piece); };

    if (!Text.empty())
    {
        // The first line leaves room for the team button; the next ones break at spaces.
        std::string_view line = Text;
        // Port-only: the rows the briefing box's 3 under its top (1998's 1 sat on its edge).
        int32_t lineY = MCClassicTokens::ChatBox::TextTop;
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

            // Port-only (Redux HD): the battle's POWER UP and POWER DOWN, which it doesn't hear while a line is typed.
            else if (event.Type == MCGuiEventType::KeyDown &&
                     (event.ScanCode == PageUpScanCode || event.ScanCode == PageDownScanCode))
            {
                ChatOf(*this).PageBack(event.ScanCode == PageUpScanCode ? 1 : -1);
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
                TakeBack();
            }
            else if (key == '\r')
            {
                if (FirstReturn)
                {
                    FirstReturn = false;
                    break;
                }

                if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
                {
                    game->SayInChat(Text, TeamButton->Pushed);
                }

                // Port-only (Redux HD): a line said shows, wherever the player had scrolled to.
                if (!Text.empty())
                {
                    ChatOf(*this).ShowNewest();
                }

                Empty();
                GuiSystem().ReleaseText();
                CursorVisible = true;
            }
            else
            {
                const char character = static_cast<char>(key);
                Add(MCChatView::AsUtf8({&character, 1}));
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

auto MCGuiChatInput::TakeText(std::string_view text) -> bool
{
    if (EventsToMissionResultsScreen == 0)
    {
        Add(text);
    }

    return true;
}

auto MCGuiChatInput::Add(std::string_view text) -> void
{
    // Port-only (Redux HD): the whole line made again as every other chat box makes it, so an emoji's words stand apart
    // from the words beside them as they do there.
    std::string typed = _Typed;
    typed += text;
    std::string line = MCChatView::AsChatBytes(typed);

    // Nothing of it shows: kept all the same, as the other boxes keep it. An emoji's joiner comes by itself on Windows,
    // before the part it joins; a '%' (the chat formatter's code) goes with the letter before it (TakeBack).
    if (line == Text)
    {
        _Typed = std::move(typed);
        return;
    }

    // A full line, cut at its last word.
    if (line.size() < Text.size())
    {
        return;
    }

    std::swap(Text, line);

    if (!DrawAndCheck(2))
    {
        // A third line: take it back.
        std::swap(Text, line);
        return;
    }

    _Typed = std::move(typed);
    EndCaret();
}

auto MCGuiChatInput::TakeBack() -> void
{
    if (Text.empty())
    {
        return;
    }

    // An emoji may be several characters, a skin tone the line doesn't say among them: taken until the line is another.
    std::string line;

    do
    {
        while (!_Typed.empty() && ContinuesUtf8(_Typed.back()))
        {
            _Typed.pop_back();
        }

        if (!_Typed.empty())
        {
            _Typed.pop_back();
        }

        line = MCChatView::AsChatBytes(_Typed);
    } while (!_Typed.empty() && line == Text);

    Text = std::move(line);
    EndCaret();
}

auto MCGuiChatInput::EndCaret() -> void
{
    SetCursorPos(static_cast<int32_t>(Text.size()));
    ShowCaret();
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

auto MCGuiChatWindow::NoticeLine(std::string_view text) -> std::string
{
    return std::format("%fc{}{}", MCLogChat::ToAllColour, text.substr(0, text.find('\0')));
}

auto MCGuiChatWindow::Read(const MCLogChat& chat) -> void
{
    if (chat.Version == _Seen)
    {
        return;
    }

    // The original scrolled its picture up by a new text's height, wiped the bottom and wrote the text there; the lines
    // are kept and Draw shows them that way: the last ones, up to the one across the window's top.
    _Seen = chat.Version;

    // Another match's (or another chat): read afresh.
    if (chat.Match != _Match)
    {
        _Match = chat.Match;
        _Lines.clear();
        _Back = 0;
    }

    // The chat's oldest gone past its most, and one taken back: what's left of these lines is the start of the chat's.
    std::erase_if(_Lines, [&chat](const ChatLine& line)
                  { return !std::ranges::contains(chat.Lines, line.Id, &MCLogChat::HistoryLine::Id); });
    int32_t added = 0;

    for (const MCLogChat::HistoryLine& said : chat.Lines | std::views::drop(_Lines.size()))
    {
        ChatLine line{.Text = DrawnText(said), .Id = said.Id};
        line.Height = GuiSystem().TextFormatter.Process(line.Text, std::nullopt, Port().Width(), 0);
        added += line.Height;
        _Lines.push_back(std::move(line));
    }

    ScrollBack(_Back > 0 ? added : 0);
}

auto MCGuiChatWindow::PlaceLines() -> void
{
    // Each line lies above the ones after it; the newest ends a row above the bottom, scrolled back as far below it.
    const int32_t bottom = Port().Height() - 1;
    auto first = _Lines.end();
    auto end = _Lines.end();
    _ShownTop = bottom + _Back;

    while (first != _Lines.begin() && bottom - _ShownTop <= Port().Height())
    {
        --first;
        _ShownTop -= first->Height;

        if (_ShownTop >= bottom)
        {
            end = first;
        }
    }

    _Shown.assign(first, end);
}

auto MCGuiChatWindow::ScrollBack(int32_t rows) -> void
{
    const int32_t height = std::ranges::fold_left(_Lines | std::views::transform(&ChatLine::Height), 0, std::plus{});
    _Back = std::clamp(_Back + rows, 0, std::max(height - (Port().Height() - 1), 0));
    PlaceLines();
}

auto MCGuiChatWindow::PageBack(int32_t pages) -> void
{
    ScrollBack(pages * (Port().Height() - BlackFont->Height()));
}

auto MCGuiChatWindow::ShowNewest() -> void
{
    ScrollBack(-_Back);
}

auto MCGuiChatWindow::MouseWheel(int32_t steps, int32_t /*xPos*/, int32_t /*yPos*/) -> bool
{
    ScrollBack(-steps * BlackFont->Height());
    return true;
}

auto MCGuiChatWindow::HandleEvent(MCGuiEvent& event) -> void
{
    MCGuiSystem& gui = GuiSystem();
    // The wheel held down on the lines has the mouse till it's let go: a click meanwhile is no finger's.
    const bool finger = !_WheelFrom.has_value();

    switch (event.Type)
    {
        case MCGuiEventType::LeftButtonDown:
        {
            if (finger)
            {
                gui.Grab(weak_from_this());
                _FingerY = event.Y;
            }
            break;
        }
        case MCGuiEventType::MouseMove:
        {
            if (finger && gui.Grabs(*this))
            {
                ScrollBack(event.Y - std::exchange(_FingerY, event.Y));
            }
            break;
        }
        case MCGuiEventType::LeftButtonUp:
        {
            if (finger && gui.Grabs(*this))
            {
                gui.Release();
            }
            break;
        }
        default:
            break;
    }

    MCGuiObject::HandleEvent(event);
}

auto MCGuiChatWindow::ShowGuiWindow(bool show) -> void
{
    MCGuiObject::ShowGuiWindow(show);

    // Put away (another page's key), it scrolls no more, and the mouse is the battle's.
    if (!show)
    {
        EndPressedWheel();
    }
}

auto MCGuiChatWindow::EndPressedWheel() -> void
{
    if (std::exchange(_WheelFrom, std::nullopt).has_value() && GuiSystem().Grabs(*this))
    {
        GuiSystem().Release();
    }
}

auto MCGuiChatWindow::FollowPressedWheel() -> void
{
    MCGuiSystem& gui = GuiSystem();
    const bool wasDown = std::exchange(_WheelDown, MCInput::GetAsyncKeyState(VK_MBUTTON) < 0);

    if (!_WheelDown || MCInput::LayerShowsScreen())
    {
        EndPressedWheel();
        return;
    }

    const MCPoint mouse = MCInput::GetCursorPos();

    if (!wasDown && gui.GrabbedObject() == nullptr && ScreenWindow()->FindObject(mouse.x, mouse.y).get() == this)
    {
        gui.Grab(weak_from_this());
        _WheelFrom = mouse.y;
        _WheelRows = 0.0f;
    }

    if (_WheelFrom.has_value())
    {
        _WheelRows += MCRmlDrawnScroll::PressedWheelSpeed(static_cast<float>(mouse.y - *_WheelFrom)) * FrameLength;
        const float whole = std::trunc(_WheelRows);
        _WheelRows -= whole;
        ScrollBack(-static_cast<int32_t>(whole));
    }
}

auto MCGuiChatWindow::ShownLines() -> const std::vector<ChatLine>&
{
    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr)
    {
        Read(game->Chat);
    }

    return _Shown;
}

auto MCGuiChatWindow::Draw() -> void
{
    // The picture was wiped to 0x10 at init, and every scroll wiped the rows it uncovered.
    VfxPaneWipe(Port().Frame(), 0x10);
    MCSmuti& formatter = GuiSystem().TextFormatter;
    FollowPressedWheel();
    const std::vector<ChatLine>& lines = ShownLines();
    int32_t lineY = _ShownTop;

    // The lines start at the window's left edge, as 1998's and 0.7.3's: 9 Dec's inset (the briefing chat's) left a
    // gap before each name.
    for (const ChatLine& chatLine : lines)
    {
        formatter.Process(chatLine.Text, Port(), 0, lineY);
        lineY += chatLine.Height;
    }

    MCGuiObject::Draw();
}
