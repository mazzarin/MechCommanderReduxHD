#include "stdafx.h"
#include "logistics/MCRoomClassic.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCChatView.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMatchOptionRows.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSmuti.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "main/MCMPPlayerLights.h"
#include "network/MCMultiPlayer.h"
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
    /// <summary>Release 12's chat history: its picture 171 wide and 100000 / 171 rows, its bottom 222 rows shown.</summary>
    constexpr int32_t HistoryWidth = 171;
    constexpr int32_t HistoryHeight = 100000 / HistoryWidth;
    constexpr int32_t HistoryShown = 222;
    constexpr int32_t HistoryShownTop = HistoryHeight - HistoryShown;

    /// <summary>The time limit's word with none (the game's string 0x37f, NONE) and the string's buffer.</summary>
    constexpr uint32_t NoTimeString = 0x37f;
    constexpr int NoTimeBuffer = 0xfe;

    /// <summary>A light's status pictures: on a team, and blinking (two, swapped every half second).</summary>
    constexpr std::string_view OnTeamLight = "art:logart/lsc_ph";
    constexpr std::array<std::string_view, 2> BlinkLights = {"art:logart/lsc_pg", "art:logart/lsc_pg1"};
    constexpr int32_t OnTeamStatus = 1;
    constexpr int32_t BlinkStatus = 2;
    constexpr uint32_t BlinkMs = 500;

    /// <summary>Release 12's RP spinners: a step, the first repeat's wait and the repeats' (MCLogSpinnerButton).</summary>
    constexpr int32_t SpinStep = 1000;
    constexpr uint32_t SpinFirstMs = 500;
    constexpr uint32_t SpinRepeatMs = 100;

    /// <summary>The update and start-waits line: its box's left and width, and the room left at the box's edges.</summary>
    constexpr int32_t FootLineLeft = 237;
    constexpr int32_t FootLineWidth = 216;
    constexpr int32_t FootLineInside = FootLineWidth - 2;

    /// <summary>The most lines of the map's description its box shows (11 at a 12-pixel pitch).</summary>
    constexpr size_t DescriptionLines = 11;

    /// <summary>
    /// Release 12's chat box (MCLogChatInput) at (8, 299), 184 x 26: its line from 20 in, the first row 160 wide (the
    /// TEAM button beside it), the rest 164 at a 11-pixel pitch; its caret a pixel after the text, three rows taller than
    /// a line. The RP boxes' (MCLogTextObject) a pixel after their figure. Each flips every 530 ms from when its box
    /// took the keys, hidden again by each key: release 12 drew its "on" in the box's black.
    /// </summary>
    namespace MCTyping
    {
        constexpr int32_t BoxLeft = 8;
        constexpr int32_t BoxTop = 299;
        constexpr int32_t BoxWidth = 184;
        constexpr int32_t TextX = 0x14;
        constexpr int32_t FirstCaretX = 0x15;
        constexpr int32_t FirstRowWidth = BoxWidth - 0x18;
        constexpr int32_t RowWidth = BoxWidth - TextX;
        constexpr int32_t RowGap = 3;
        constexpr int32_t TextTop = 1;
        constexpr uint32_t CaretBlinkMs = 530;
        constexpr std::array<int32_t, 2> PointsLeft = {271, 465};
    }

    /// <summary>The CLASSIC document's RP boxes.</summary>
    constexpr std::array<const char*, 2> PointsIds = {"c-points1", "c-points2"};
    constexpr const char* SayId = "say";
    /// <summary>The chat scroll bar's rail in the chat window: its 13 x 5 tile from under the up arrow to the down's
    /// foot (release 12's MCScrollPane).</summary>
    constexpr int32_t RailTop = 7;
    constexpr int32_t RailBottom = 222;
    constexpr int32_t RailTile = 5;
    constexpr const char* ValueAttribute = "value";

    /// <summary>
    /// Release 12's MATCH OPTIONS list (its MCLogOptionList and MCLogScrollList, as MCMatchOptionsTab set them): its
    /// place on the screen, rows two lines of 11, ten shown under the titles and over the status line, the setting
    /// boxes 64 wide, the descriptions running to the scroll bar.
    /// </summary>
    namespace MCOptionList
    {
        constexpr int32_t Left = 2;
        constexpr int32_t Top = 0x42;
        constexpr int32_t Width = 0xbf;
        constexpr int32_t Height = 0x10a;
        constexpr int32_t RowHeight = 22;
        constexpr int32_t LinesPerRow = 2;
        constexpr int32_t LineHeight = RowHeight / LinesPerRow;
        constexpr int32_t TitleTop = 4;
        constexpr int32_t TitleLineY = 14;
        constexpr int32_t RowsTop = 16;
        constexpr int32_t StatusHeight = 16;
        constexpr int32_t StatusTextOffset = 5;
        constexpr int32_t ScrollBarWidth = 9;
        constexpr int32_t TextOffset = 2;
        constexpr int32_t HeadingLeft = 6;
        constexpr int32_t NameLeft = 14;
        constexpr int32_t BoxTextLeft = 4;
        constexpr int32_t MinThumbHeight = 8;
        constexpr int32_t SettingWidth = 64;
        constexpr int32_t SettingGap = 8;
        constexpr int32_t ScrollBarLeft = Width - 1 - ScrollBarWidth;
        constexpr int32_t SettingLeft = ScrollBarLeft - SettingGap - SettingWidth;
        constexpr int32_t NameWidth = SettingLeft - SettingGap - NameLeft;
        constexpr int32_t LineWidth = ScrollBarLeft - SettingGap / 2 - NameLeft;
        constexpr int32_t VisibleRows = (Height - RowsTop - StatusHeight) / RowHeight;
        constexpr int32_t TrackHeight = VisibleRows * RowHeight;
        constexpr std::string_view OptionTitle = "OPTION";
        constexpr std::string_view SettingTitle = "SETTING";
        constexpr std::string_view LockedHint = "THE HOST SETS THESE.";
        /// <summary>A change's sound (MCLogOptionList's ChangedSound).</summary>
        constexpr uint32_t ChangedSound = 15;
        /// <summary>RmlUi's right mouse button.</summary>
        constexpr int RightButton = 1;

        /// <summary>Its colours, the logistics palette's entries (lsrupm05).</summary>
        constexpr std::string_view Fill = "#000000";        // 0x10
        constexpr std::string_view Outline = "#303030";     // 0x13
        constexpr std::string_view Track = "#202020";       // 0x12
        constexpr std::string_view Thumb = "#747474";       // 0x17
        constexpr std::string_view Line = "#404040";        // 0x14
        constexpr std::string_view HoverLine = "#7cd4ec";   // 0xe3
        constexpr std::string_view Title = "#949494";       // 0x19
        constexpr std::string_view Name = "#7cd4ec";        // 0xe3
        constexpr std::string_view Dim = "#646464";         // 0x16
        constexpr std::string_view Description = "#949494"; // 0x19
        constexpr std::string_view BoxText = "#dcdcdc";     // 0x1d
        constexpr std::string_view Heading = "#fca03c";     // 0xac
        constexpr std::string_view Hint = "#7cd4ec";        // 0xe3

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

    /// <summary><paramref name="text"/> cut to <paramref name="width"/> pixels as MCGuiFont::WriteString cut it.</summary>
    std::string CutTo(const MCGuiFont& font, std::string text, int32_t width)
    {
        while (!text.empty() && width < font.Width(text))
        {
            text.pop_back();
        }

        return text;
    }

    /// <summary>The players' numbers as the lights and names number them: by id, from 1.</summary>
    int NumberOf(const std::vector<MCRoomModel::MCPlayer>& players, uint32_t id)
    {
        const auto found = std::ranges::find(players, id, &MCRoomModel::MCPlayer::Id);
        return found != players.end() ? static_cast<int>(found - players.begin()) + 1 : 0;
    }
}

MCRoomClassic::MCRoomClassic(MCRoomScreen& screen) : _Screen(screen)
{
    for (int32_t y = RailTop; y < RailBottom; y += RailTile)
    {
        _Rail.push_back(MCBox{.Y = y});
    }
}

void MCRoomClassic::Bind(MCRmlModel& model)
{
    _Model = model;
    model.Value("c_ticker", _Ticker);
    model.Value("c_clock", _Clock);
    model.List("c_lights", _Lights, std::pair{"number", &MCLight::Number}, std::pair{"status", &MCLight::Status});
    model.Value("c_options_front", _OptionsFront);
    model.Value("c_chat_blink", _ChatBlink);
    model.List("c_chat", _ChatRuns, std::pair{"x", &MCRun::X}, std::pair{"y", &MCRun::Y},
               std::pair{"family", &MCRun::Family}, std::pair{"height", &MCRun::Height},
               std::pair{"shown", &MCRun::Shown}, std::pair{"text", &MCRun::Text});
    model.Value("c_team_chat", _TeamChat);
    model.List("c_say_runs", _SayRuns, std::pair{"x", &MCRun::X}, std::pair{"y", &MCRun::Y},
               std::pair{"text", &MCRun::Text});
    model.Value("c_chat_caret_on", _ChatCaretOn);
    model.Value("c_chat_caret_x", _ChatCaretX);
    model.Value("c_chat_caret_y", _ChatCaretY);
    model.Value("c_points_caret_on", _PointsCaretOn);
    model.Value("c_points_caret_x", _PointsCaretX);
    const auto names = [&model](const std::string& name, std::vector<MCName>& list)
    {
        model.List(name, list, std::pair{"open", &MCName::Open}, std::pair{"id", &MCName::Id},
                   std::pair{"number", &MCName::Number}, std::pair{"name", &MCName::Name});
    };

    names("c_pool", _Pool);
    names("c_slots1", _Slots1);
    names("c_slots2", _Slots2);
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
    model.Value("c_is_top1", _IsOnTop[0]);
    model.Value("c_is_top2", _IsOnTop[1]);
    model.Value("c_load_map_on", _LoadMapOn);
    model.Value("c_begin_on", _BeginOn);
    model.Value("c_waits", _Waits);
    model.Value("c_waits_left", _WaitsLeft);
    model.Value("c_update", _Update);
    model.Value("c_update_left", _UpdateLeft);
    model.List("c_opt_texts", _OptTexts, std::pair{"x", &MCText::X}, std::pair{"y", &MCText::Y},
               std::pair{"text", &MCText::Text}, std::pair{"colour", &MCText::Colour});
    model.List("c_rail", _Rail, std::pair{"x", &MCBox::X}, std::pair{"y", &MCBox::Y}, std::pair{"width", &MCBox::Width},
               std::pair{"height", &MCBox::Height}, std::pair{"colour", &MCBox::Colour});
    model.List("c_opt_boxes", _OptBoxes, std::pair{"x", &MCBox::X}, std::pair{"y", &MCBox::Y},
               std::pair{"width", &MCBox::Width}, std::pair{"height", &MCBox::Height},
               std::pair{"colour", &MCBox::Colour});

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
                        Set("c_ticker", _Ticker, MCChatView::AsUtf8(players[static_cast<size_t>(number - 1)].Name));
                    }
                });
    model.Event("c_tab",
                [this, argument](const Rml::VariantList& arguments) { PressTab(argument(arguments, 0) != 0); });
    model.Event("c_spin", [this, argument](const Rml::VariantList& arguments)
                { PressSpin(static_cast<int8_t>(argument(arguments, 0)), argument(arguments, 1)); });
    model.Event("c_spin_stop", [this](const Rml::VariantList&) { _Spinning.reset(); });
    model.Event("c_tech",
                [this, argument](const Rml::VariantList& arguments)
                {
                    PressTech(static_cast<int8_t>(argument(arguments, 0)),
                              argument(arguments, 1) != 0 ? MCRoomModel::Clan : MCRoomModel::InnerSphere);
                });
    model.Event("c_team_chat", [this](const Rml::VariantList&) { Set("c_team_chat", _TeamChat, !_TeamChat); });
    model.Event("c_leave", [this](const Rml::VariantList&) { _Screen.PressLeave(); });
    model.Event("c_load_map", [this](const Rml::VariantList&) { _Screen.PressChooseMap(); });
    model.Event("c_begin",
                [this](const Rml::VariantList&)
                {
                    if (Room().LetsIn())
                    {
                        _Screen.PressLetIn();
                        return;
                    }

                    _Screen.PressBegin();
                });
    model.Event("c_update", [this](const Rml::VariantList&) { _Screen.PressUpdate(); });
    // MATCH OPTIONS' list: the mouse over it lights the host's setting box under it; a press changes it (or pages the
    // list); the wheel scrolls it a row a notch.
    model.Event("c_opt_move",
                [this, argument](const Rml::VariantList& arguments)
                {
                    const auto [x, y] = OnList(argument(arguments, 0), argument(arguments, 1));
                    _OptHovered = ChangeableAt(x, y);
                });
    model.Event("c_opt_leave", [this](const Rml::VariantList&) { _OptHovered.reset(); });
    model.Event("c_opt_press",
                [this, argument](const Rml::VariantList& arguments)
                {
                    const auto [x, y] = OnList(argument(arguments, 0), argument(arguments, 1));
                    PressOption(x, y, argument(arguments, 2) == MCOptionList::RightButton ? -1 : 1);
                });
    model.Event("c_opt_wheel",
                [this](const Rml::VariantList& arguments)
                {
                    const float delta = !arguments.empty() ? arguments[0].Get<float>() : 0.0f;
                    const int32_t step = delta > 0.0f ? 1 : delta < 0.0f ? -1 : 0;
                    _OptFirst =
                        std::clamp(_OptFirst + step, 0,
                                   std::max(static_cast<int32_t>(_OptSlots.size()) - MCOptionList::VisibleRows, 0));
                });
}

void MCRoomClassic::TypedPoints(int8_t team, const std::string& typed)
{
    // The host's RP boxes take digits as they're typed, as release 12's did (its MCLogTextObject).
    if (_Hosting && _CanForces)
    {
        _Screen.TypePoints(team, typed.empty() ? std::string("0") : typed);
    }
}

void MCRoomClassic::Said(const std::string& line)
{
    // TEAM's button pressed in, a player on a team says it to the team (release 12's MCLogChatInput).
    _Screen.Say(line, _TeamChat && _CanTeamChat);
}

void MCRoomClassic::OnShow()
{
    // Release 12's room opened on its chat (MCSessionScreen::Activate).
    Set("c_options_front", _OptionsFront, false);
    _Spinning.reset();
}

template <typename T> void MCRoomClassic::Keep(MCRmlModel& model, const char* name, T& value, T now)
{
    if (value == now)
    {
        return;
    }

    value = std::move(now);
    model.Changed(name);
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
    ShowTop(model, players);
    ShowNames(model, players);
    ShowMission(model);
    ShowTeams(model, players, foot);
    ShowChat(model);
    ShowFoot(model, foot);
    ShowOptions(model);
    ShowTyping(model);
}

void MCRoomClassic::ShowTyping(MCRmlModel& model)
{
    using namespace MCTyping;
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();

    if (!document.has_value())
    {
        return;
    }

    Rml::Context* context = document->get().GetContext();
    const Rml::Element* focused = context != nullptr ? context->GetFocusElement() : nullptr;
    const std::string focusedId = focused != nullptr ? focused->GetId() : std::string();
    const Rml::Element* say = document->get().GetElementById(SayId);
    const std::string typed =
        say != nullptr ? MCChatView::AsChatBytes(say->GetAttribute<Rml::String>(ValueAttribute, "")) : std::string();
    const auto pointsAt = std::ranges::find(PointsIds, focusedId);
    const bool onPoints = pointsAt != PointsIds.end();
    const std::string pointsTyped = onPoints ? focused->GetAttribute<Rml::String>(ValueAttribute, "") : std::string();
    const MCGuiFont& font = *WhiteFont;
    const uint32_t now = MCPort::Milliseconds();

    // The keys moved: the new box's blink starts from now; an RP box let go hides its caret, the chat's stays.
    if (focusedId != _FocusedId)
    {
        _FocusedId = focusedId;
        _FocusFrom = now;
        _Ticks = 0;
        _PointsCaret = false;
        _PointsTyped = pointsTyped;
    }

    // A key typed hides the box's caret, its blink's ticks running on (release 12's RestartBlink).
    if (onPoints && pointsTyped != _PointsTyped)
    {
        _PointsTyped = pointsTyped;
        _PointsCaret = false;
    }

    if (typed != _Typed)
    {
        _TypedIn = true;
        _Typed = typed;
        _ChatCaret = false;

        // The line's rows: the first as far as fits beside TEAM, the rest broken at spaces.
        std::vector<MCRun> runs;
        std::string_view line = _Typed;
        int32_t rowTop = BoxTop + TextTop;
        const auto write = [&runs, &font](int32_t y, std::string_view text)
        {
            runs.push_back(MCRun{.X = BoxLeft + TextX,
                                 .Y = y,
                                 .Family = MCRmlGameFonts::FamilyOf(font),
                                 .Height = font.Height(),
                                 .Shown = font.Height(),
                                 .Text = MCChatView::AsUtf8(text)});
        };

        if (!line.empty())
        {
            int32_t fits = font.CharactersToWidth(line, FirstRowWidth, false);

            while (fits > 0 && std::cmp_less(fits, line.size()))
            {
                write(rowTop, line.substr(0, static_cast<size_t>(fits)));
                line.remove_prefix(static_cast<size_t>(fits));
                fits = font.CharactersToWidth(line, RowWidth, true);
                rowTop += RowGap + font.Height();
            }

            write(rowTop, line);
        }

        Keep(model, "c_say_runs", _SayRuns, std::move(runs));
    }

    // The box with the keys blinks: each tick flips its caret.
    if (focusedId == SayId || onPoints)
    {
        const uint32_t ticks = (now - _FocusFrom) / CaretBlinkMs;
        bool& caret = onPoints ? _PointsCaret : _ChatCaret;
        caret = (ticks - _Ticks) % 2 == 1 ? !caret : caret;
        _Ticks = ticks;
    }

    // The chat's caret after the line's last row (release 12 measured its rows without breaking at spaces).
    std::string_view line = _Typed;
    int32_t x = _TypedIn ? TextX : FirstCaretX;
    int32_t y = 0;

    if (!line.empty())
    {
        int32_t fits = font.CharactersToWidth(line, FirstRowWidth, false);

        while (fits > 0 && std::cmp_less(fits, line.size()))
        {
            line.remove_prefix(static_cast<size_t>(fits));
            fits = font.CharactersToWidth(line, RowWidth, false);
            y += font.Height() + RowGap;
        }

        x = font.Width(line) + TextX + 1;
    }

    Keep(model, "c_chat_caret_on", _ChatCaretOn, _ChatCaret);
    Keep(model, "c_chat_caret_x", _ChatCaretX, BoxLeft + x);
    Keep(model, "c_chat_caret_y", _ChatCaretY, BoxTop + y);
    // An RP box's after its figure.
    const size_t pointsBox = onPoints ? static_cast<size_t>(pointsAt - PointsIds.begin()) : 0;
    Keep(model, "c_points_caret_on", _PointsCaretOn, onPoints && _PointsCaret);
    Keep(model, "c_points_caret_x", _PointsCaretX, PointsLeft[pointsBox] + LgWhiteFont->Width(_PointsTyped) + 1);
}

void MCRoomClassic::ShowTop(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players)
{
    Keep(model, "c_clock", _Clock, MCPort::StrTime());

    // A light a player, by id: lit while on a team; blinking once the player checked in (release 12's MCSessionScreen
    // and MCMPPlayerLights).
    const std::shared_ptr<MCMPPlayerLights> lights = GlobalLog()->PlayerLights;
    std::vector<MCLight> shown;

    for (const MCRoomModel::MCPlayer& player : players)
    {
        const auto status = [&lights, &player]
        {
            if (lights == nullptr)
            {
                return 0;
            }

            const auto light = std::ranges::find(lights->PlayerIDs, player.Id);
            return light != lights->PlayerIDs.end()
                       ? lights->PlayerStatus[static_cast<size_t>(light - lights->PlayerIDs.begin())]
                       : 0;
        }();
        const std::string_view picture =
            status == BlinkStatus ? BlinkLights[(MCPort::Milliseconds() / BlinkMs) % BlinkLights.size()]
            : player.Team != MCRoomModel::NoTeam || status == OnTeamStatus ? OnTeamLight
                                                                           : std::string_view();
        shown.push_back(MCLight{.Number = static_cast<int>(shown.size()) + 1, .Status = std::string(picture)});
    }

    Keep(model, "c_lights", _Lights, std::move(shown));
}

void MCRoomClassic::ShowNames(MCRmlModel& model, const std::vector<MCRoomModel::MCPlayer>& players)
{
    // The players on no team down the list by id; each team's three places (release 12's MCPlayerNameObject).
    std::vector<MCName> pool;
    std::array<std::vector<MCName>, 2> slots;

    for (std::vector<MCName>& team : slots)
    {
        team.resize(MCRoomModel::TeamSlots);
    }

    for (const MCRoomModel::MCPlayer& player : players)
    {
        const MCName name{.Open = false,
                          .Id = static_cast<int>(player.Id),
                          .Number = NumberOf(players, player.Id),
                          .Name = MCChatView::AsUtf8(player.Name)};

        if ((player.Team == MCRoomModel::Team1 || player.Team == MCRoomModel::Team2) && player.Slot >= 0 &&
            static_cast<size_t>(player.Slot) < MCRoomModel::TeamSlots)
        {
            slots[static_cast<size_t>(player.Team - MCRoomModel::Team1)][static_cast<size_t>(player.Slot)] = name;
            continue;
        }

        pool.push_back(name);
    }

    Keep(model, "c_pool", _Pool, std::move(pool));
    Keep(model, "c_slots1", _Slots1, std::move(slots[0]));
    Keep(model, "c_slots2", _Slots2, std::move(slots[1]));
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
    Keep(model, "c_tech1", _Tech1, room.TechBase(MCRoomModel::Team1) == MCRoomModel::Clan ? 1 : 0);
    Keep(model, "c_tech2", _Tech2, room.TechBase(MCRoomModel::Team2) == MCRoomModel::Clan ? 1 : 0);

    // The points as figures (release 12's boxes had no commas), a box being typed in kept as typed; and each team's
    // points per player on it.
    const MCOptionalRef<Rml::ElementDocument> document = _Screen.Document();
    const Rml::Element* focused = document.has_value() && document->get().GetContext() != nullptr
                                      ? document->get().GetContext()->GetFocusElement()
                                      : nullptr;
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
    // Laid out again only when the chat has new lines (or was cleared).
    const std::shared_ptr<MCLogChat> chat = GlobalLog()->Chat;

    if (chat == nullptr)
    {
        return;
    }

    const std::pair<size_t, size_t> from{chat->LinesAdded, chat->Clears};

    if (_ChatFrom != from)
    {
        _ChatFrom = from;
        Keep(model, "c_chat", _ChatRuns, ChatRuns(*chat));
    }

    // Port-only (release 12's MCMatchOptionsTab): MULTIPLAYER CHAT's tab blinks behind MATCH OPTIONS while a line
    // came that the chat hasn't shown.
    if (!_OptionsFront)
    {
        _ChatSeen = chat->LinesAdded;
    }

    Keep(model, "c_chat_blink", _ChatBlink,
         _OptionsFront && chat->LinesAdded > _ChatSeen && (MCPort::Milliseconds() / BlinkMs) % 2 == 0);
}

void MCRoomClassic::ShowFoot(MCRmlModel& model, const MCFoot& foot)
{
    const MCRoomModel& room = Room();
    Keep(model, "c_load_map_on", _LoadMapOn, foot.Hosting);
    Keep(model, "c_begin_on", _BeginOn, foot.Hosting && foot.CanBegin);

    // Whom the start waits for, centred and cut to its box; else the update's line, centred (release 12's
    // DrawStartWaits and MCUpdateNotice).
    const MCGuiFont& font = *WhiteFont;
    const std::string waits = CutTo(font, room.StartWaits, FootLineInside);
    Keep(model, "c_waits", _Waits, MCChatView::AsUtf8(waits));
    Keep(model, "c_waits_left", _WaitsLeft,
         FootLineLeft + std::max((FootLineWidth - font.Width(room.StartWaits)) / 2, 1));
    const std::string update = room.StartWaits.empty() ? foot.Update : std::string();
    Keep(model, "c_update", _Update, MCChatView::AsUtf8(update));
    Keep(model, "c_update_left", _UpdateLeft, FootLineLeft + (FootLineWidth - font.Width(update)) / 2);
}

std::vector<MCRoomClassic::MCRun> MCRoomClassic::ChatRuns(const MCLogChat& chat)
{
    MCSmuti& formatter = GuiSystem().TextFormatter;
    std::vector<MCRun> runs;
    // Each line's strip as release 12 measured it when the line came (MCLogChat::AddLine: no port), stacked up from the
    // history's bottom; its text written into its strip, nothing of it below the strip's end.
    int32_t moved = 0;

    for (size_t at = chat.Lines.size(); at-- > 0;)
    {
        const std::string& text = chat.Lines[at].Text;
        const int32_t used = formatter.Process(text, std::nullopt, HistoryWidth, 0);
        const int32_t bottom = HistoryHeight - 1 - moved;
        const int32_t top = bottom - used;
        moved += used;

        if (bottom < HistoryShownTop)
        {
            break;
        }

        std::vector<MCSmuti::MCRun> written;
        formatter.Runs = written;
        formatter.Process(text, std::nullopt, HistoryWidth, top);
        formatter.Runs.reset();

        for (const MCSmuti::MCRun& run : written)
        {
            const int32_t height = run.Font != nullptr ? run.Font->Height() : 0;
            const int32_t shown = std::min(height, bottom - run.Y + 1);

            if (run.Font == nullptr || shown <= 0 || run.Y + height <= HistoryShownTop)
            {
                continue;
            }

            runs.push_back(MCRun{.X = run.X,
                                 .Y = run.Y - HistoryShownTop,
                                 .Family = MCRmlGameFonts::FamilyOf(*run.Font),
                                 .Height = height,
                                 .Shown = shown,
                                 .Text = MCChatView::AsUtf8(run.Text)});
        }
    }

    return runs;
}

void MCRoomClassic::ShowOptions(MCRmlModel& model)
{
    using namespace MCOptionList;
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    std::vector<MCText> texts;
    std::vector<MCBox> boxes;

    if (!_OptionsFront || game == nullptr)
    {
        Keep(model, "c_opt_texts", _OptTexts, std::move(texts));
        Keep(model, "c_opt_boxes", _OptBoxes, std::move(boxes));
        return;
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

    const auto firstHeldMore = [&rows](int32_t row) { return rows[static_cast<size_t>(row)].IsHeading() ? 0 : 1; };

    if (held != _OptHeld || _OptSlots.empty())
    {
        _OptHeld = held;
        _OptHeldLines.assign(rows.size(), {});
        _OptSlots.clear();

        for (size_t row = 0; row < rows.size(); ++row)
        {
            const auto option = static_cast<int32_t>(row);
            _OptHeldLines[row] = WrapLines(held[row], LineWidth);
            _OptSlots.push_back(MCSlot{.Row = option});
            const auto further = std::max(static_cast<int32_t>(_OptHeldLines[row].size()) - firstHeldMore(option), 0);

            for (int32_t part = 1; part <= (further + LinesPerRow - 1) / LinesPerRow; part++)
            {
                _OptSlots.push_back(MCSlot{.Row = option, .Part = part});
            }
        }

        _OptFirst = std::clamp(_OptFirst, 0, std::max(static_cast<int32_t>(_OptSlots.size()) - VisibleRows, 0));
    }

    // An option under a held heading is held by it.
    const auto heldReason = [&rows, &held](int32_t row) -> std::string_view
    {
        if (!held[static_cast<size_t>(row)].empty() || rows[static_cast<size_t>(row)].IsHeading())
        {
            return held[static_cast<size_t>(row)];
        }

        for (int32_t above = row - 1; above >= 0; above--)
        {
            if (rows[static_cast<size_t>(above)].IsHeading())
            {
                return held[static_cast<size_t>(above)];
            }
        }

        return {};
    };

    const auto write = [&texts](int32_t x, int32_t y, std::string_view text, std::string_view colour, int32_t width)
    {
        const auto fits = static_cast<size_t>(std::max(WhiteFont->CharactersToWidth(text, width, false), 0));
        const std::string_view shown = text.substr(0, fits);

        if (!shown.empty())
        {
            texts.push_back(MCText{.X = x, .Y = y, .Text = MCChatView::AsUtf8(shown), .Colour = std::string(colour)});
        }

        return WhiteFont->Width(shown);
    };

    const auto fill = [&boxes](int32_t x0, int32_t y0, int32_t x1, int32_t y1, std::string_view colour)
    {
        boxes.push_back(
            MCBox{.X = x0, .Y = y0, .Width = x1 - x0 + 1, .Height = y1 - y0 + 1, .Colour = std::string(colour)});
    };

    const auto outline = [&fill](int32_t x0, int32_t y0, int32_t x1, int32_t y1, std::string_view colour)
    {
        fill(x0, y0, x1, y0, colour);
        fill(x0, y1, x1, y1, colour);
        fill(x0, y0, x0, y1, colour);
        fill(x1, y0, x1, y1, colour);
    };

    // The frame: its fill and outline, the titles' rule, the scroll bar, the status line.
    const auto slots = static_cast<int32_t>(_OptSlots.size());
    fill(0, 0, Width - 1, Height - 1, Fill);
    outline(0, 0, Width - 1, Height - 1, Outline);
    fill(1, TitleLineY, Width - 2, TitleLineY, Line);
    fill(ScrollBarLeft, RowsTop, Width - 3, RowsTop + TrackHeight - 1, Track);
    const int32_t thumbHeight = std::clamp(TrackHeight * VisibleRows / std::max(slots, 1), MinThumbHeight, TrackHeight);
    const int32_t thumbTop = RowsTop + (TrackHeight - thumbHeight) * _OptFirst / std::max(slots - VisibleRows, 1);
    fill(ScrollBarLeft, thumbTop, Width - 3, thumbTop + thumbHeight - 1, Thumb);
    const int32_t statusTop = Height - StatusHeight;
    fill(1, statusTop, Width - 2, statusTop, Line);
    write(HeadingLeft, statusTop + StatusTextOffset, _Hosting ? std::string_view() : LockedHint, Hint,
          Width - 2 * HeadingLeft);
    write(HeadingLeft, TitleTop, OptionTitle, Title, SettingLeft - HeadingLeft);
    write(SettingLeft + BoxTextLeft, TitleTop, SettingTitle, Title, SettingWidth);

    // The rows shown: a heading on its second line; an option's name and what it does (or why it's held), its setting
    // in its box; a held reason's further lines under its row.
    const int32_t shownSlots = std::min(VisibleRows, slots - _OptFirst);

    for (int32_t shown = 0; shown < shownSlots; shown++)
    {
        const MCSlot& slot = _OptSlots[static_cast<size_t>(_OptFirst + shown)];
        const MCOptionRow& row = rows[static_cast<size_t>(slot.Row)];
        const int32_t top = RowsTop + shown * RowHeight;
        const std::vector<std::string>& lines = _OptHeldLines[static_cast<size_t>(slot.Row)];

        if (slot.Part > 0)
        {
            const int32_t first = (slot.Part - 1) * LinesPerRow + firstHeldMore(slot.Row);

            for (int32_t line = 0; line < LinesPerRow && first + line < static_cast<int32_t>(lines.size()); line++)
            {
                write(NameLeft, top + line * LineHeight + TextOffset, lines[static_cast<size_t>(first + line)], Heading,
                      LineWidth);
            }

            continue;
        }

        if (row.IsHeading())
        {
            write(HeadingLeft, top + LineHeight + TextOffset, row.Label, Heading, ScrollBarLeft - HeadingLeft);
            continue;
        }

        const bool shows = heldReason(slot.Row).empty();
        write(NameLeft, top + TextOffset, row.Label, shows ? Name : Dim, NameWidth);

        if (!lines.empty())
        {
            write(NameLeft, top + LineHeight + TextOffset, lines.front(), Heading, LineWidth);
        }
        else
        {
            write(NameLeft, top + LineHeight + TextOffset,
                  row.Line != nullptr ? row.Line() : std::string(row.Description), Description, LineWidth);
        }

        outline(SettingLeft, top, SettingLeft + SettingWidth - 1, top + LineHeight - 2,
                _OptHovered == slot.Row ? HoverLine : Line);
        const int value = row.Value.has_value() ? row.Value->get() : 0;
        const auto choice = std::ranges::find(row.Choices, value, &MCOptionChoice::Value);
        write(SettingLeft + BoxTextLeft, top + 1, choice != row.Choices.end() ? choice->Name : std::string_view("?"),
              shows ? BoxText : Dim, SettingWidth - 2 * BoxTextLeft);
    }

    Keep(model, "c_opt_texts", _OptTexts, std::move(texts));
    Keep(model, "c_opt_boxes", _OptBoxes, std::move(boxes));
}

std::pair<int, int> MCRoomClassic::OnList(int x, int y) const
{
    const Rml::Vector2i window = _Screen.Layer().Context().GetDimensions();
    const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.x, window.y);
    const auto stage = [](int at, int from, int size, int screen)
    { return size > 0 ? static_cast<int>(std::floor(static_cast<double>(at - from) * screen / size)) : 0; };
    return {stage(x, view.X, view.Width, MCRmlClassic::ScreenWidth) - MCOptionList::Left,
            stage(y, view.Y, view.Height, MCRmlClassic::ScreenHeight) - MCOptionList::Top};
}

std::optional<int32_t> MCRoomClassic::ChangeableAt(int x, int y) const
{
    using namespace MCOptionList;
    const int shown = (y - RowsTop) / RowHeight;

    if (!_Hosting || y < RowsTop || shown >= VisibleRows || _OptFirst + shown >= static_cast<int>(_OptSlots.size()) ||
        x < 1 || x >= ScrollBarLeft)
    {
        return std::nullopt;
    }

    const int32_t row = _OptSlots[static_cast<size_t>(_OptFirst + shown)].Row;
    const std::span<const MCOptionRow> rows = MatchOptionRows();

    if (rows[static_cast<size_t>(row)].IsHeading() || !MatchOptionHeld(row).empty())
    {
        return std::nullopt;
    }

    return row;
}

void MCRoomClassic::PressOption(int x, int y, int step)
{
    using namespace MCOptionList;

    // The scroll bar: a page up or down of the thumb (release 12's PressScrollBar, its drag left out).
    if (x >= ScrollBarLeft && x < Width - 1 && y >= RowsTop && y < RowsTop + TrackHeight)
    {
        const auto slots = static_cast<int32_t>(_OptSlots.size());
        const int32_t thumbHeight =
            std::clamp(TrackHeight * VisibleRows / std::max(slots, 1), MinThumbHeight, TrackHeight);
        const int32_t thumbTop = RowsTop + (TrackHeight - thumbHeight) * _OptFirst / std::max(slots - VisibleRows, 1);

        if (y < thumbTop || y >= thumbTop + thumbHeight)
        {
            _OptFirst = std::clamp(_OptFirst + (y < thumbTop ? -VisibleRows : VisibleRows), 0,
                                   std::max(slots - VisibleRows, 0));
        }

        return;
    }

    // An option the host can change steps to its next value offered (the right button the one before), sent as the
    // host's change.
    const std::optional<int32_t> row = ChangeableAt(x, y);

    if (!row.has_value())
    {
        return;
    }

    const MCOptionRow& option = MatchOptionRows()[static_cast<size_t>(*row)];
    std::vector<int32_t> offered;

    for (const MCOptionChoice& choice : option.Choices)
    {
        if (choice.Offered == nullptr || choice.Offered())
        {
            offered.push_back(choice.Value);
        }
    }

    if (offered.empty() || !option.Value.has_value())
    {
        return;
    }

    const auto found = std::ranges::find(offered, option.Value->get());
    const ptrdiff_t at = found != offered.end() ? std::distance(offered.begin(), found) : 0;
    const ptrdiff_t count = std::ssize(offered);
    const int32_t value = offered[static_cast<size_t>(((at + step) % count + count) % count)];
    option.Value->get() = value;
    PlayLogSound(ChangedSound);

    if (option.Changed != nullptr)
    {
        option.Changed(value);
    }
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
    _Screen.TypePoints(team, std::to_string(points));
}

void MCRoomClassic::PressTech(int8_t team, int8_t techBase)
{
    // The toggle clicked comes in front of its pair (release 12's: a child clicked was brought to front).
    const size_t at = static_cast<size_t>(team - MCRoomModel::Team1);
    Set(at == 0 ? "c_is_top1" : "c_is_top2", _IsOnTop[at], techBase == MCRoomModel::InnerSphere);

    if (_Hosting && _CanForces)
    {
        _Screen.PickTechBase(team, techBase);
    }
}

const char* MCRoomClassic::PointsId(size_t at)
{
    return PointsIds[at];
}
