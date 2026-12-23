#include "stdafx.h"
#include "logistics/MCRoomClassic.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMatchOptionRows.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSmuti.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "main/MCMPPlayerLights.h"
#include "network/MCMultiPlayer.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlModel.h"
#include "ui/MCRmlScreen.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;
    using namespace MCClassicTokens::Room;

    /// <summary>The time limit's word with none (the game's string 0x37f, NONE) and the string's buffer.</summary>
    constexpr uint32_t NoTimeString = 0x37f;
    constexpr int NoTimeBuffer = 0xfe;

    /// <summary>Release 12's RP spinners' step (MCLogSpinnerButton).</summary>
    constexpr int32_t SpinStep = 1000;

    /// <summary>The chat's box.</summary>
    constexpr const char* SayId = "say";

    /// <summary>The CLASSIC document's chat's scroll bar, and its RP boxes.</summary>
    constexpr const char* ChatBarId = "chat-bar";

    /// <summary>Port-only: the room's lists as <see cref="MCRoomClassic::ListAt"/> numbers them.</summary>
    constexpr int ChatList = 0;
    constexpr int OptionsList = 1;

    /// <summary>
    /// Port-only: room.rml's boxes a list is under, the first an element stands in its own; none of the chat's line typed
    /// and TEAM, which stand in its window.
    /// </summary>
    struct MCListBox
    {
        std::string_view Id;
        std::optional<MCRmlScreen::MCDrawnList> List;
    };

    constexpr std::array<MCListBox, 6> ListBoxes = {
        {{"say", std::nullopt},
         {"team", std::nullopt},
         {ChatBarId, MCRmlScreen::MCDrawnList{.Which = ChatList, .OnColumn = true}},
         {"chat-window", MCRmlScreen::MCDrawnList{.Which = ChatList}},
         {"option-bar", MCRmlScreen::MCDrawnList{.Which = OptionsList, .OnColumn = true}},
         {"options", MCRmlScreen::MCDrawnList{.Which = OptionsList}}}};
    constexpr std::array<const char*, 2> PointsIds = {"c-points1", "c-points2"};

    /// <summary>
    /// The text box of <paramref name="document"/> that has the keys (the chat's, an RP box), none with no such one: a
    /// click on its words gives them to a part inside it, which the context says is in focus.
    /// </summary>
    Rml::Element* TypedIn(Rml::ElementDocument& document)
    {
        for (const char* id : {SayId, PointsIds[0], PointsIds[1]})
        {
            if (Rml::Element* box = document.GetElementById(id); box != nullptr && box->IsPseudoClassSet("focus"))
            {
                return box;
            }
        }

        return nullptr;
    }

    constexpr const char* ValueAttribute = "value";

    /// <summary>Port-only: what a right-click on a player the host can remove does, said on the ticker.</summary>
    constexpr std::string_view RemoveHelp = "RIGHT-CLICK: REMOVE";
    constexpr std::string_view LockedHint = "THE HOST SETS THESE.";
    constexpr std::string_view DifficultyLabel = "DIFFICULTY";
    constexpr std::string_view DifficultyLine = "APPLIES TO EVERY PLAYER.";
    /// <summary>A change's sound (MCLogOptionList's ChangedSound).</summary>
    constexpr uint32_t ChangedSound = 15;
    /// <summary>RmlUi's right mouse button.</summary>
    constexpr int RightButton = 1;
    /// <summary>
    /// Port-only: how much wider a setting's box grows on a wide stage, for MISSION'S naming the mission's own.
    /// </summary>
    constexpr int WiderBox = 40;
    /// <summary>The looks of a slot's words (room.rcss).</summary>
    constexpr std::string_view NameLook = "name";
    constexpr std::string_view LineLook = "line";
    constexpr std::string_view HeadingLook = "heading";
    constexpr std::string_view HeldLook = "held";
    /// <summary>The room's picture, SESSION CONTROL pressed in, and EXIT MULTIPLAYER plain, lit and held.</summary>
    constexpr std::string_view Background = "art:ses_bk00";
    constexpr std::string_view SessionArt = "art:bg_session";
    constexpr std::string_view ExitPlainArt = "art:bn_exit";
    constexpr std::string_view ExitLitArt = "art:bh_exit";
    constexpr std::string_view ExitHeldArt = "art:bg_exit";
    /// <summary>The foot's lines past the first stand this far apart, the box growing up from its place.</summary>
    constexpr int FootLineStep = 10;

    /// <summary>
    /// The lines <paramref name="text"/> wraps over at <paramref name="width"/> pixels in the white font: broken at
    /// spaces, a word wider than a line cut where it fills one (release 12's WrapLines).
    /// </summary>
    std::vector<std::string> WrapLines(std::string_view text, int32_t width)
    {
        std::vector<std::string> lines;

        while (!text.empty())
        {
            int32_t fits = WhiteFont->CharactersToWidth(text, width, true);

            if (fits <= 0)
            {
                fits = std::max(WhiteFont->CharactersToWidth(text, width, false), 1);
            }

            lines.emplace_back(text.substr(0, static_cast<size_t>(fits)));
            text.remove_prefix(static_cast<size_t>(fits));

            while (text.starts_with(' '))
            {
                text.remove_prefix(1);
            }
        }

        return lines;
    }

    /// <summary><paramref name="text"/> as far as it fits <paramref name="width"/> pixels of the white font, for the document.</summary>
    std::string Fitted(std::string_view text, int32_t width)
    {
        const int32_t fits = std::max(WhiteFont->CharactersToWidth(text, width, false), 0);
        return MCChatView::AsUtf8(text.substr(0, static_cast<size_t>(fits)));
    }

    MCRoomModel& Room()
    {
        return GlobalLog()->Room;
    }

    /// <summary>The 1998 bytes of a line as the remade screens' text (UTF-8), tabs as spaces as 1998's text box drew them.</summary>
    std::string Shown(std::string_view bytes)
    {
        std::string text(bytes);
        std::ranges::replace(text, '\t', ' ');
        return MCChatView::AsUtf8(text);
    }

}

MCRoomClassic::MCRoomClassic(MCRoomScreen& screen) : _Screen(screen), _ChatScroll(HistoryShown)
{
}

void MCRoomClassic::Bind(MCRmlModel& model)
{
    _Model = model;
    model.Value("c_ticker", _Ticker);
    model.Value("c_clock", _Clock);
    model.List("c_lights", _Lights, std::pair{"number", &MCLight::Number}, std::pair{"status", &MCLight::Status});
    model.Value("c_stage_width", _StageWidth);
    model.Value("c_wide", _Wide);
    MCPainter::Bind(model, "c_back", _Back);
    MCPainter::Bind(model, "c_session", _Session);
    MCPainter::Bind(model, "c_exit_plain", _ExitPlain);
    MCPainter::Bind(model, "c_exit_lit", _ExitLit);
    MCPainter::Bind(model, "c_exit_held", _ExitHeld);
    model.Value("c_help", _Help);
    model.Value("c_options_front", _OptionsFront);
    model.Value("c_chat_blink", _ChatBlink);
    MCPainter::Bind(model, "c_chat", _ChatDrawn);
    model.Value("c_team_chat", _TeamChat);
    model.Value("c_points_caret_on", _PointsCaretOn);
    model.Value("c_points_caret_x", _PointsCaretX);
    model.Value("c_mission", _Mission);
    model.Value("c_map", _Map);
    model.Value("c_time", _Time);
    model.Value("c_map_picture", _MapPicture);
    model.List("c_description", _Description);
    model.Value("c_points1", _Points1);
    model.Value("c_points2", _Points2);
    model.Value("c_each1", _Each1);
    model.Value("c_each2", _Each2);
    model.Value("c_tech1", _Tech1);
    model.Value("c_tech2", _Tech2);
    model.Value("c_tech_front1", _TechFront[0]);
    model.Value("c_tech_front2", _TechFront[1]);
    model.Value("c_load_map_on", _LoadMapOn);
    model.Value("c_begin_on", _BeginOn);
    model.Value("c_lets_in", _LetsIn);
    model.List("c_waits", _Waits, std::pair{"text", &MCFootRow::Text}, std::pair{"left", &MCFootRow::Left},
               std::pair{"top", &MCFootRow::Top});
    model.Value("c_waits_top", _WaitsTop);
    model.Value("c_waits_height", _WaitsHeight);
    model.Value("c_update", _Update);
    model.Value("c_update_left", _UpdateLeft);
    model.List("c_options", _Options, std::pair{"row", &MCOptionSlot::Row}, std::pair{"first", &MCOptionSlot::First},
               std::pair{"first_look", &MCOptionSlot::FirstLook}, std::pair{"second", &MCOptionSlot::Second},
               std::pair{"second_look", &MCOptionSlot::SecondLook}, std::pair{"setting", &MCOptionSlot::Setting},
               std::pair{"value", &MCOptionSlot::Value}, std::pair{"can", &MCOptionSlot::Can},
               std::pair{"dim", &MCOptionSlot::Dim});
    model.Value("c_opt_first", _OptFirst);
    model.Value("c_opt_box_left", _OptBoxLeft);
    model.Value("c_opt_box_width", _OptBoxWidth);
    model.Value("c_opt_thumb_top", _OptThumbTop);
    model.Value("c_opt_thumb_height", _OptThumbHeight);
    model.Value("c_opt_hint", _OptHint);

    const auto argument = [](const Rml::VariantList& arguments, size_t at)
    { return arguments.size() > at ? arguments[at].Get<int>() : 0; };
    // Pointing at a light puts its player's name on the ticker, which keeps it (release 12's MCMPPlayerLightsView).
    model.Event("c_light",
                [this, argument](const Rml::VariantList& arguments)
                {
                    const std::vector<MCRoomModel::MCPlayer> players = Room().Players();
                    const int number = argument(arguments, 0);

                    if (number >= 1 && static_cast<size_t>(number) <= players.size())
                    {
                        // Port fix: a player's name is UTF-8 already (the session's); taken for the chat's 1998
                        // bytes, an accented letter or a ™ was encoded twice (Ã©).
                        Set("c_ticker", _Ticker, players[static_cast<size_t>(number - 1)].Name);
                    }
                });
    model.Event("c_tab",
                [this, argument](const Rml::VariantList& arguments) { PressTab(argument(arguments, 0) != 0); });
    model.Event("c_spin", [this, argument](const Rml::VariantList& arguments)
                { PressSpin(static_cast<int8_t>(argument(arguments, 0)), argument(arguments, 1)); });
    model.Event("c_spin_stop", [this](const Rml::VariantList&) { _Spinning.reset(); });
    model.Event(
        "c_tech", [this, argument](const Rml::VariantList& arguments)
        { PressTech(static_cast<int8_t>(argument(arguments, 0)), static_cast<int8_t>(argument(arguments, 1))); });
    model.Event("c_team_chat",
                [this](const Rml::VariantList&) { Set("c_team_chat", _TeamChat, _CanTeamChat && !_TeamChat); });
    model.Event("c_leave", [this](const Rml::VariantList&) { _Screen.PressLeave(); });
    model.Event("c_load_map", [this](const Rml::VariantList&) { _Screen.PressChooseMap(); });
    model.Event("c_begin",
                [this](const Rml::VariantList&)
                {
                    if (_LetsIn)
                    {
                        _Screen.PressLetIn();
                        return;
                    }

                    _Screen.PressBegin();
                });
    model.Event("c_update", [this](const Rml::VariantList&) { MCRoomScreen::PressUpdate(); });
    model.Event("c_remove_help", [this, argument](const Rml::VariantList& arguments)
                { Set("c_help", _Help, argument(arguments, 0) != 0 ? std::string(RemoveHelp) : std::string()); });
    model.Event("c_switch_help",
                [this, argument](const Rml::VariantList& arguments)
                {
                    Set("c_help", _Help,
                        argument(arguments, 0) != 0 ? std::string(MCClassicTokens::StyleSwitch::Help) : std::string());
                });
    // MATCH OPTIONS: a row pressed steps its option on (the right button back); the wheel scrolls the list a row a
    // notch, a press on the scroll bar's track a page, and its thumb goes with the mouse.
    // Port-only (the 0.8.6 trial's playtest): a co-op room's DIFFICULTY steps as a match option does, the host's.
    model.Event("c_opt_step",
                [argument](const Rml::VariantList& arguments)
                {
                    const int row = argument(arguments, 0);
                    const int steps = argument(arguments, 1) == RightButton ? -1 : 1;

                    if (row == DifficultyRow ? MCCoopSession::StepDifficulty(steps) : StepMatchOption(row, steps))
                    {
                        PlayLogSound(ChangedSound);
                    }
                });
    model.Event("c_opt_wheel",
                [this](const Rml::VariantList& arguments)
                {
                    // A slot a notch; a trackpad's small turns add up to one.
                    _OptWheel += !arguments.empty() ? arguments[0].Get<float>() : 0.0f;
                    const float notches = std::trunc(_OptWheel);
                    _OptWheel -= notches;
                    ScrollOptions(_OptFirst + static_cast<int>(notches));
                });
    model.Event("c_opt_page", [this, argument](const Rml::VariantList& arguments)
                { ScrollOptions(_OptFirst + argument(arguments, 0) * OptionList::VisibleRows); });
    model.Event("c_opt_grab", [this, argument](const Rml::VariantList& arguments)
                { _ThumbHeld = MCThumbHeld{.Y = argument(arguments, 0), .First = _OptFirst}; });
    model.Event("c_opt_drag",
                [this, argument](const Rml::VariantList& arguments)
                {
                    const int travel = OptionList::TrackHeight - ThumbHeight();

                    if (_ThumbHeld.has_value() && travel > 0)
                    {
                        const int most = static_cast<int>(_Options.size()) - OptionList::VisibleRows;
                        const int moved = argument(arguments, 0) - _ThumbHeld->Y;
                        ScrollOptions(_ThumbHeld->First +
                                      static_cast<int>(std::lround(static_cast<double>(moved) * most / travel)));
                    }
                });
    model.Event("c_opt_drop", [this](const Rml::VariantList&) { _ThumbHeld.reset(); });
    // The chat's scroll bar, as BRIEFING's: its arrows, its track and its slider.
    const auto chatRow = [this, argument](const Rml::VariantList& arguments)
    { return argument(arguments, 0) - ChatBarTop(); };
    model.Event("c_chat_press",
                [this, chatRow, argument](const Rml::VariantList& arguments)
                {
                    // The left button alone, and only once there's a line to scroll (BRIEFING's panes' rule).
                    if (argument(arguments, 1) == 0 && _ChatScroll.ContentHeight() > 0)
                    {
                        _ChatMouse = chatRow(arguments);
                        _ChatScroll.Press(_ChatMouse);
                        _ChatRepeatAt = MCClassicParts::NowMs() + MCClassicTokens::Scroll::RepeatMs;
                    }
                });
    model.Event("c_chat_drag",
                [this, chatRow](const Rml::VariantList& arguments)
                {
                    _ChatMouse = chatRow(arguments);

                    if (_ChatScroll.Grabbed())
                    {
                        _ChatScroll.Drag(_ChatMouse);
                    }
                });
    model.Event("c_chat_release", [this](const Rml::VariantList&) { _ChatScroll.Release(true); });
    model.Event("c_chat_wheel",
                [this](const Rml::VariantList& arguments)
                {
                    const float delta = !arguments.empty() ? arguments[0].Get<float>() : 0.0f;
                    // A trackpad's small turns add up to parts of a notch, as BRIEFING's panes take them.
                    _ChatWheel += delta * static_cast<float>(MCClassicParts::WheelParts);
                    const float parts = std::trunc(_ChatWheel);
                    _ChatWheel -= parts;
                    _ChatScroll.Wheel(static_cast<int>(parts));
                });
}

void MCRoomClassic::TypedPoints(int8_t team, const std::string& typed) const
{
    // The host's RP boxes take digits as they're typed, as release 12's did (its MCLogTextObject).
    if (_Hosting && _CanForces)
    {
        MCRoomScreen::TypePoints(team, typed.empty() ? std::string("0") : typed);
    }
}

void MCRoomClassic::Said(const std::string& line) const
{
    // TEAM's button pressed in, a player on a team says it to the team (release 12's MCLogChatInput).
    MCRoomScreen::Say(line, _TeamChat);
}

void MCRoomClassic::Unbind()
{
    _Model.reset();
    _Spinning.reset();
    _ThumbHeld.reset();
    _ChatScroll.Release(false);
    _FocusedId.clear();
    // The mouse is over nothing of the next document it shows: no leaving to clear it.
    _Help.clear();
}

void MCRoomClassic::Take(bool optionsFront, bool teamChat, const std::string& typed)
{
    _Box.Take(typed);
    Set("c_options_front", _OptionsFront, optionsFront);
    Set("c_team_chat", _TeamChat, teamChat);

    // Port fix (Redux HD): what MODERN's room showed is seen: MULTIPLAYER CHAT's tab blinked behind MATCH OPTIONS for it,
    // with nothing said too.
    if (const MCOptionalRef<MCLogChat> chat = MenusChat(); chat.has_value())
    {
        _ChatSeen = chat->get().Version;
    }
}

void MCRoomClassic::OnShow()
{
    // Release 12's room opened on its chat (MCSessionScreen::Activate).
    Set("c_options_front", _OptionsFront, false);
    _Spinning.reset();
}

void MCRoomClassic::SayToAll()
{
    Set("c_team_chat", _TeamChat, false);
}

template <typename T> void MCRoomClassic::Keep(MCRmlModel& model, const char* name, T& value, T now)
{
    if constexpr (std::is_same_v<T, std::vector<MCDrawn>>)
    {
        if (!MCPainter::Finish(now, value))
        {
            return;
        }
    }

    model.Keep(name, value, std::move(now));
}

template <typename T> void MCRoomClassic::Set(const char* name, T& value, T now)
{
    if (_Model.has_value())
    {
        Keep(_Model->get(), name, value, std::move(now));
    }
}

void MCRoomClassic::Show(MCRmlModel& model, const MCFoot& foot)
{
    _Hosting = foot.Hosting;
    _CanForces = foot.CanForces;
    _CanTeamChat = foot.CanTeamChat;

    // A spinner held steps on: after half a second, then every tenth.
    if (_Spinning.has_value() && MCPort::Milliseconds() >= _Spinning->NextMs)
    {
        Spin(_Spinning->Team, _Spinning->Step);
        _Spinning->NextMs = MCPort::Milliseconds() + SpinRepeatMs;
    }

    const std::vector<MCRoomModel::MCPlayer> players = Room().Players();
    ShowStage(model);
    ShowTop(model, players);
    ShowMission(model);
    ShowTeams(model, players, foot);
    ShowChat(model);
    ShowFoot(model, foot);
    ShowOptions(model, foot);
    ShowTyping(model);
}

void MCRoomClassic::ShowTyping(MCRmlModel& model)
{
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();

    if (!document.has_value())
    {
        return;
    }

    Rml::Element* focused = TypedIn(document->get());
    const std::string focusedId = focused != nullptr ? focused->GetId() : std::string();
    Rml::Element* say = document->get().GetElementById(SayId);

    // The chat's box placed first: the line cut to the rows it holds.
    if (say != nullptr)
    {
        MCClassicMatch::TypeAtEnd(*say);
    }

    _Box.Place(BoxLeft, BoxTop, _Wide);
    const std::string typed = say != nullptr ? _Box.Typed(*say) : std::string();
    const auto pointsAt = std::ranges::find(PointsIds, focusedId);
    const bool onPoints = pointsAt != PointsIds.end();

    // The RP box's line grows at its end too (release 12's boxes), where its caret is drawn: cleared, it reads 0.
    if (onPoints)
    {
        MCClassicMatch::TypeAtEnd(*focused);
    }

    const std::string pointsTyped = onPoints ? focused->GetAttribute<Rml::String>(ValueAttribute, "") : std::string();
    const uint32_t now = MCPort::Milliseconds();

    // The chat's box: its rows and caret (the caret stays as it was when the keys move away, as release 12's did), drawn
    // with the window it's in.
    _Box.Update(focusedId == SayId, typed, now);

    if (!_OptionsFront)
    {
        std::vector<MCDrawn> drawn;
        MCPainter painter(drawn);
        MCClassicMatch::PaintChatWindow(painter, {.Left = OptionList::Left,
                                                  .Top = OptionList::Top,
                                                  .Height = OptionList::Height,
                                                  .Extra = _Wide,
                                                  .Runs = _ChatRuns,
                                                  .Scroll = _ChatScroll,
                                                  .Box = _Box});
        Keep(model, "c_chat", _ChatDrawn, std::move(drawn));
    }

    // An RP box's caret: the keys moved to it, its blink starts from now; let go, it hides.
    if (focusedId != _FocusedId)
    {
        _FocusedId = focusedId;
        _FocusFrom = now;
        _Ticks = 0;
        _PointsCaret = false;
        _PointsTyped = pointsTyped;
    }

    // A key typed hides it, its blink's ticks running on (release 12's RestartBlink); each tick flips it.
    if (onPoints && pointsTyped != _PointsTyped)
    {
        _PointsTyped = pointsTyped;
        _PointsCaret = false;
    }

    if (onPoints)
    {
        const uint32_t ticks = (now - _FocusFrom) / CaretBlinkMs;
        _PointsCaret = (ticks - _Ticks) % 2 == 1 ? !_PointsCaret : _PointsCaret;
        _Ticks = ticks;
    }

    // A pixel after its figure.
    const size_t pointsBox = onPoints ? static_cast<size_t>(pointsAt - PointsIds.begin()) : 0;
    Keep(model, "c_points_caret_on", _PointsCaretOn, onPoints && _PointsCaret);
    Keep(model, "c_points_caret_x", _PointsCaretX,
         PointsLeft[pointsBox] + MCRmlGameFonts::WidthShown(*LgWhiteFont, _PointsTyped) + 1);
}

void MCRoomClassic::ShowTop(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players)
{
    Keep(model, "c_clock", _Clock, MCPort::StrTime());

    // Release 12's MCSessionScreen and MCMPPlayerLights.
    Keep(model, "c_lights", _Lights, MCClassicMatch::Lights(players));
}

void MCRoomClassic::ShowStage(MCRmlModel& model)
{
    // As BRIEFING's (MCCampaignClassic): the stage as wide as the window, the left column taking what's past 640, the
    // rest of the page 1998's moved right (it fills the window's height, so past 16:9 too).
    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    const int width = MCRmlClassic::FillingWidth(window.x, window.y);
    const std::pair<int, bool> from{width, MCHdArt::Active()};

    if (_StageFrom == from)
    {
        return;
    }

    _StageFrom = from;
    Keep(model, "c_stage_width", _StageWidth, width);
    Keep(model, "c_wide", _Wide, width - ScreenWidth);
    std::vector<MCDrawn> back;
    MCPainter(back).PictureInBands(ScreenWidth, ScreenHeight, Background, _Wide, Bands, RetailPicture);
    Keep(model, "c_back", _Back, std::move(back));
    // The bar's two buttons, as much wider as the column.
    const auto button = [this, &model](const char* name, std::vector<MCDrawn>& list, std::string_view art)
    {
        using namespace MCClassicTokens::Campaign;
        std::vector<MCDrawn> drawn;
        MCPainter painter(drawn);

        if (_Wide > 0)
        {
            painter.PictureWidened(
                0, 0, ButtonWidth, ButtonHeight, art, _Wide,
                {.Bottom = ButtonHeight, .SliceLeft = ButtonSliceLeft, .SliceWidth = ButtonSliceWidth});
        }
        else
        {
            painter.Picture(0, 0, ButtonWidth, ButtonHeight, art);
        }

        Keep(model, name, list, std::move(drawn));
    };

    button("c_session", _Session, SessionArt);
    button("c_exit_plain", _ExitPlain, ExitPlainArt);
    button("c_exit_lit", _ExitLit, ExitLitArt);
    button("c_exit_held", _ExitHeld, ExitHeldArt);
    const int boxWidth = OptionList::SettingWidth + std::min(_Wide, WiderBox);
    Keep(model, "c_opt_box_width", _OptBoxWidth, boxWidth);
    Keep(model, "c_opt_box_left", _OptBoxLeft, OptionList::ScrollBarLeft + _Wide - OptionList::SettingGap - boxWidth);
}

void MCRoomClassic::ShowMission(MCRmlModel& model)
{
    // The mission's names and time limit as its packet gives them, and its description's lines as written (release 12's
    // MCSessionScreen: none wrapped, each cut at the box's edge).
    const MCRoomModel& room = Room();
    const bool hasMap = room.HasMission();
    Keep(model, "c_mission", _Mission, hasMap ? Shown(room.MissionName) : std::string());
    Keep(model, "c_map", _Map, hasMap ? Shown(room.MapName) : std::string());
    Keep(model, "c_time", _Time,
         hasMap && !room.MissionTime.empty() ? room.MissionTime : LoadGameString(NoTimeString, NoTimeBuffer));
    Keep(model, "c_map_picture", _MapPicture,
         hasMap && !room.MapFile.empty() ? std::format("{}{}", MCRmlArt::TerrainScheme, room.MapFile) : std::string());
    std::vector<std::string> lines;

    for (const std::string& line : hasMap ? room.Description : std::vector<std::string>{})
    {
        if (lines.size() == DescriptionLines)
        {
            break;
        }

        lines.push_back(Shown(line));
    }

    Keep(model, "c_description", _Description, std::move(lines));
}

void MCRoomClassic::ShowTeams(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players, const MCFoot& foot)
{
    const MCRoomModel& room = Room();
    Keep(model, "c_tech1", _Tech1, static_cast<int>(room.TechBase(MCRoomModel::Team1)));
    Keep(model, "c_tech2", _Tech2, static_cast<int>(room.TechBase(MCRoomModel::Team2)));

    // The points as figures (release 12's boxes had no commas), a box being typed in kept as typed; and each team's
    // points per player on it.
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();
    const Rml::Element* focused = document.has_value() ? TypedIn(document->get()) : nullptr;
    const auto typing = [focused](size_t at) { return focused != nullptr && focused->GetId() == PointsIds[at]; };
    std::array<std::string*, 2> points = {&_Points1, &_Points2};
    std::array<std::string*, 2> each = {&_Each1, &_Each2};
    const std::array<const char*, 2> pointsNames = {"c_points1", "c_points2"};
    const std::array<const char*, 2> eachNames = {"c_each1", "c_each2"};

    for (const int8_t team : {MCRoomModel::Team1, MCRoomModel::Team2})
    {
        const size_t at = static_cast<size_t>(team - MCRoomModel::Team1);
        const int32_t teamPoints = room.Points(team);

        if (!typing(at) || !foot.Hosting)
        {
            Keep(model, pointsNames[at], *points[at], std::to_string(teamPoints));
        }

        const auto onTeam = std::ranges::count(players, team, &MCRoomModel::MCPlayer::Team);
        Keep(model, eachNames[at], *each[at],
             std::to_string(teamPoints / std::max<int32_t>(static_cast<int32_t>(onTeam), 1)));
    }
}

void MCRoomClassic::ShowChat(MCRmlModel& model)
{
    const MCOptionalRef<MCLogChat> chat = MenusChat();

    if (!chat.has_value())
    {
        return;
    }

    const uint64_t version = chat->get().Version;
    MCClassicMatch::FollowHistory(chat->get(), HistoryWidth + _Wide, _ChatFrom, _ChatRuns, _ChatScroll);

    // A scroll arrow held repeats, as BRIEFING's does.
    if (_ChatScroll.HeldArrow() != 0 && MCClassicParts::NowMs() >= _ChatRepeatAt)
    {
        _ChatRepeatAt = MCClassicParts::NowMs() + MCClassicTokens::Scroll::RepeatMs;
        _ChatScroll.Repeat(_ChatMouse);
    }

    // Port-only (release 12's MCMatchOptionsTab): MULTIPLAYER CHAT's tab blinks behind MATCH OPTIONS while a line
    // came that the chat hasn't shown.
    if (!_OptionsFront)
    {
        _ChatSeen = version;
    }

    // TEAM's button comes back out for a player no longer on a team, whose lines go to all.
    Keep(model, "c_team_chat", _TeamChat, _TeamChat && _CanTeamChat);
    Keep(model, "c_chat_blink", _ChatBlink,
         _OptionsFront && version > _ChatSeen && (MCPort::Milliseconds() / BlinkMs) % 2 == 0);
}

void MCRoomClassic::ShowFoot(MCRmlModel& model, const MCFoot& foot)
{
    Keep(model, "c_load_map_on", _LoadMapOn, foot.CanTeams);
    Keep(model, "c_begin_on", _BeginOn, foot.CanBegin);
    Keep(model, "c_lets_in", _LetsIn, foot.LetsIn);

    // Whom the start waits for, centred in its box, over as many lines as it takes (release 12 cut it at the box's
    // edge), the box growing up from its place; else the update's line, centred (release 12's DrawStartWaits and
    // MCUpdateNotice).
    const MCGuiFont& font = *WhiteFont;

    if (const float share = MCRmlGameFonts::Lettering().Share; _WaitsFrom != foot.Waits || _WaitsShare != share)
    {
        _WaitsFrom = foot.Waits;
        _WaitsShare = share;
        const std::vector<std::string> lines = WrapLines(foot.Waits, FootLineInside);
        const int more = std::max(static_cast<int>(lines.size()) - 1, 0) * FootLineStep;
        std::vector<MCFootRow> rows;

        for (const std::string& line : lines)
        {
            rows.push_back(MCFootRow{.Text = MCChatView::AsUtf8(line),
                                     .Left = FootLineLeft +
                                             std::max((FootLineWidth - MCRmlGameFonts::WidthShown(font, line)) / 2, 1),
                                     .Top = WaitsTextTop - more + static_cast<int>(rows.size()) * FootLineStep});
        }

        Keep(model, "c_waits", _Waits, std::move(rows));
        Keep(model, "c_waits_top", _WaitsTop, FootLineTop - more);
        Keep(model, "c_waits_height", _WaitsHeight, FootLineHeight + more);
    }

    const std::string update = foot.Waits.empty() ? foot.Update : std::string();
    Keep(model, "c_update", _Update, MCChatView::AsUtf8(update));
    Keep(model, "c_update_left", _UpdateLeft,
         FootLineLeft + (FootLineWidth - MCRmlGameFonts::WidthShown(font, update)) / 2);
}

std::vector<MCRoomClassic::MCOptionSlot> MCRoomClassic::OptionSlots(const MCFoot& foot) const
{
    const int nameWidth = _OptBoxLeft - OptionList::SettingGap - OptionList::NameLeft;
    const int lineWidth = OptionList::LineWidth + _Wide;
    const int valueWidth = _OptBoxWidth - 2 * OptionList::BoxTextLeft;
    std::vector<MCOptionSlot> slots;

    // Port-only: a co-op campaign's own.
    if (foot.Difficulty.has_value())
    {
        slots.push_back(MCOptionSlot{.Row = DifficultyRow,
                                     .First = std::string(DifficultyLabel),
                                     .FirstLook = std::string(NameLook),
                                     .Second = Fitted(DifficultyLine, lineWidth),
                                     .SecondLook = std::string(LineLook),
                                     .Setting = true,
                                     .Value = Fitted(*foot.Difficulty, valueWidth),
                                     .Can = foot.CanDifficulty});
        return slots;
    }

    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr)
    {
        return slots;
    }

    // The rows' values as the match plays them; each option a player's game lacks held, saying whose (release 12's
    // ShowMatchOptions), its reason wrapped over its row's second line and slots under it.
    ReadMatchOptions();
    const std::span<const MCOptionRow> rows = MatchOptionRows();
    std::vector<std::string> held(rows.size());

    for (const MCMatchOptionHold& hold : MatchOptionHolds(*game))
    {
        if (hold.Row >= 0 && static_cast<size_t>(hold.Row) < held.size())
        {
            held[static_cast<size_t>(hold.Row)] = hold.Why;
        }
    }

    for (size_t at = 0; at < rows.size(); ++at)
    {
        const MCOptionRow& row = rows[at];
        const auto option = static_cast<int32_t>(at);
        const std::vector<std::string> why = WrapLines(held[at], lineWidth);
        // A heading is on its slot's second line, its reason all under it; an option's reason starts on its second.
        size_t line = 0;

        if (row.IsHeading())
        {
            slots.push_back(
                MCOptionSlot{.Second = Fitted(row.Label, OptionList::ScrollBarLeft + _Wide - OptionList::HeadingLeft),
                             .SecondLook = std::string(HeadingLook)});
        }
        else
        {
            const MCMatchOptionNow now = MatchOptionNow(option);
            const auto choice =
                std::ranges::find(row.Choices, row.Value.has_value() ? row.Value->get() : 0, &MCOptionChoice::Value);
            // MISSION'S names the mission's own where the box holds it.
            const std::string_view plain = choice != row.Choices.end() ? choice->Name : std::string_view("?");
            const bool whole = !now.Name.empty() && WhiteFont->Width(now.Name) <= valueWidth;
            const std::string second = !why.empty()          ? why.front()
                                       : row.Line != nullptr ? row.Line()
                                                             : std::string(row.Description);
            slots.push_back(MCOptionSlot{.Row = option,
                                         .First = Fitted(row.Label, nameWidth),
                                         .FirstLook = std::string(NameLook),
                                         .Second = Fitted(second, lineWidth),
                                         .SecondLook = std::string(why.empty() ? LineLook : HeldLook),
                                         .Setting = true,
                                         .Value = Fitted(whole ? std::string_view(now.Name) : plain, valueWidth),
                                         .Can = CanSetMatchOption(option),
                                         .Dim = !MatchOptionHeld(option).empty()});
            line = why.empty() ? 0 : 1;
        }

        for (; line < why.size(); line += OptionList::LinesPerRow)
        {
            const std::string second = line + 1 < why.size() ? why[line + 1] : std::string();
            slots.push_back(MCOptionSlot{.First = Fitted(why[line], lineWidth),
                                         .FirstLook = std::string(HeldLook),
                                         .Second = Fitted(second, lineWidth),
                                         .SecondLook = std::string(HeldLook)});
        }
    }

    return slots;
}

void MCRoomClassic::ShowOptions(MCRmlModel& model, const MCFoot& foot)
{
    // Read while the list shows.
    if (!_OptionsFront)
    {
        _ThumbHeld.reset();
        return;
    }

    MCOptionsFrom from{.Played = MatchOptionsKey(),
                       .Difficulty = foot.Difficulty,
                       .CanDifficulty = foot.CanDifficulty,
                       .Wide = _Wide,
                       .Hosting = _Hosting};
    std::ranges::transform(Room().Players(), std::back_inserter(from.Names), &MCRoomModel::MCPlayer::Name);

    if (from != _OptionsFrom)
    {
        _OptionsFrom = std::move(from);
        _OptionsMade++;
        Keep(model, "c_options", _Options, OptionSlots(foot));
    }

    Keep(model, "c_opt_hint", _OptHint, _Hosting ? std::string() : std::string(LockedHint));
    ScrollOptions(_OptFirst);
}

int MCRoomClassic::ThumbHeight() const
{
    return std::clamp(OptionList::TrackHeight * OptionList::VisibleRows /
                          std::max(static_cast<int>(_Options.size()), 1),
                      OptionList::MinThumbHeight, OptionList::TrackHeight);
}

void MCRoomClassic::ScrollOptions(int first)
{
    const int most = std::max(static_cast<int>(_Options.size()) - OptionList::VisibleRows, 0);
    const int height = ThumbHeight();
    Set("c_opt_first", _OptFirst, std::clamp(first, 0, most));
    Set("c_opt_thumb_height", _OptThumbHeight, height);
    Set("c_opt_thumb_top", _OptThumbTop, (OptionList::TrackHeight - height) * _OptFirst / std::max(most, 1));
}

std::optional<MCRmlScreen::MCDrawnList> MCRoomClassic::ListAt(Rml::Vector2i point) const
{
    for (const Rml::Element* at = _Screen.Layer().Context().GetElementAtPoint(Rml::Vector2f(point)); at != nullptr;
         at = at->GetParentNode())
    {
        const auto box = std::ranges::find(ListBoxes, at->GetId(), &MCListBox::Id);

        if (box == ListBoxes.end())
        {
            continue;
        }

        std::optional<MCRmlScreen::MCDrawnList> list = box->List;

        if (!list.has_value() || !(list->Which == ChatList ? _ChatScroll.Scrolls() : OptionsScroll()))
        {
            return std::nullopt;
        }

        list->Offset = list->Which == ChatList ? _ChatScroll.Offset() : _OptFirst;
        list->Length = list->Which == ChatList ? _ChatScroll.ContentHeight() : static_cast<int>(_Options.size());
        return list;
    }

    return std::nullopt;
}

bool MCRoomClassic::ScrollList(int which, float pixels)
{
    // The other tab's list came to the front since.
    if (which != (_OptionsFront ? OptionsList : ChatList))
    {
        return false;
    }

    const float rows = pixels / MCRmlClassic::PixelsAStagePixel(_Screen.Layer().Context().GetDimensions(), _StageWidth);

    if (which == ChatList)
    {
        return _ChatScroll.Move(rows);
    }

    if (!OptionsScroll())
    {
        return false;
    }

    // Its slots stand whole: to the one nearest, what's short of it or past it kept for the next move.
    constexpr float Half = 0.5f;
    _OptMoved += rows / static_cast<float>(OptionList::RowHeight);
    const float whole = std::floor(_OptMoved + Half);
    _OptMoved -= whole;
    ScrollOptions(_OptFirst + static_cast<int>(whole));
    return true;
}

bool MCRoomClassic::OptionsScroll() const
{
    return _Options.size() > OptionList::VisibleRows;
}

int MCRoomClassic::ChatBarTop() const
{
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();
    Rml::Element* bar = document.has_value() ? document->get().GetElementById(ChatBarId) : nullptr;
    return bar != nullptr ? static_cast<int>(std::lround(bar->GetAbsoluteOffset(Rml::BoxArea::Border).y)) : 0;
}

void MCRoomClassic::PressTab(bool options)
{
    if (_OptionsFront == options)
    {
        return;
    }

    Set("c_options_front", _OptionsFront, options);
    PlayLogSound(MCRmlKit::TabSound);
}

void MCRoomClassic::PressSpin(int8_t team, int step)
{
    // The host's spinners step at once, then again while held; a guest's do nothing (release 12's looked the same).
    if (!_Hosting || !_CanForces)
    {
        return;
    }

    Spin(team, step);
    _Spinning = MCSpin{.Team = team, .Step = step, .NextMs = MCPort::Milliseconds() + SpinFirstMs};
}

void MCRoomClassic::Spin(int8_t team, int step)
{
    const int32_t points = std::max(Room().Points(team) + step * SpinStep, 0);
    MCRoomScreen::TypePoints(team, std::to_string(points));
}

void MCRoomClassic::PressTech(int8_t team, int8_t techBase)
{
    // The toggle clicked comes in front of its pair (release 12's: a child clicked was brought to front).
    const size_t at = static_cast<size_t>(team - MCRoomModel::Team1);
    Set(at == 0 ? "c_tech_front1" : "c_tech_front2", _TechFront[at], static_cast<int>(techBase));

    if (_Hosting && _CanForces)
    {
        _Screen.PickTechBase(team, techBase);
    }
}

MCRoomClassic::MCSeen MCRoomClassic::Seen() const
{
    return {.Wide = _Wide,
            .OptionsFront = _OptionsFront,
            .FirstOption = _OptFirst,
            .OptionSlots = static_cast<int>(_Options.size()),
            .Ticker = _Ticker,
            .Help = _Help,
            .TeamChat = _TeamChat,
            .ChatOffset = _ChatScroll.Offset(),
            .ChatBlink = _ChatBlink,
            .OptionsMade = _OptionsMade,
            .Waits = [this]
            {
                std::vector<std::string> lines;
                std::ranges::transform(_Waits, std::back_inserter(lines), &MCFootRow::Text);
                return lines;
            }()};
}

size_t MCRoomClassic::PointsAt(std::string_view id)
{
    return static_cast<size_t>(std::ranges::find(PointsIds, id) - PointsIds.begin());
}

const char* MCRoomClassic::PointsId(size_t at)
{
    return PointsIds[at];
}
