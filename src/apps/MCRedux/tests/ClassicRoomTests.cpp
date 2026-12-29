#include "stdafx.h"
#include "ClassicStage.h"
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiGlobals.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCChooseCampaignWindow.h"
#include "logistics/MCChooseMapWindow.h"
#include "logistics/MCClassicMatch.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCCoopRoomView.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMatchOptionRows.h"
#include "logistics/MCMatchOptionsWindow.h"
#include "logistics/MCRoomClassic.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCGameDataHash.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMcoSeats.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRoomEnd.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "sprite/MCHdArt.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>

#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the room in its two skins, the remade one and 0.7.3's
// (logistics/MCRoomClassic), over the one room they share (logistics/MCRoomScreen): the same actions by the mouse and
// the keys do the same in both, 0.7.3's at every window size; and, with --classic-room-shots <folder>, its pictures.

using MCClassicTokens::Room::OptionList::HeadingLeft;
using MCTestGuest::Guest;
using MCTestGuest::Host;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;
namespace Places = MCClassicTokens::Room;
namespace OptionPlaces = MCClassicTokens::Room::OptionList;

namespace
{
    constexpr std::string_view HostName = "Commander";
    constexpr std::string_view GuestName = "Guest";
    constexpr std::string_view GameName = "Test game";
    constexpr std::string_view LongNamesAddress = "127.0.0.1:29702";
    /// <summary>
    /// The longest names a room shows, each in the widest letter: a player's (its box's 16 letters: LAN's and INTERNET's
    /// name), a game's (HOST GAME's 24).
    /// </summary>
    constexpr std::string_view LongestPlayer = "WWWWWWWWWWWWWWWW";
    constexpr std::string_view LongestGuest = "MMMMMMMMMMMMMMMM";
    constexpr std::string_view LongestGame = "WWWWWWWWWWWWWWWWWWWWWWWW";
    constexpr std::string_view RemadeAddress = "127.0.0.1:29855";
    constexpr std::string_view ClassicAddress = "127.0.0.1:29857";
    constexpr std::string_view CampaignAddress = "127.0.0.1:29606";
    constexpr std::string_view CoopPort = "127.0.0.1:29607";
    constexpr std::string_view ShotsAddress = "127.0.0.1:29859";
    constexpr std::string_view GuestShotsPort = "29861";
    constexpr std::string_view SwitchAddress = "127.0.0.1:29137";
    constexpr std::string_view MapsAddress = "127.0.0.1:29138";
    constexpr std::string_view HandoverAddress = "127.0.0.1:29490";
    constexpr std::string_view NoticesAddress = "127.0.0.1:29701";
    constexpr std::string_view SayerNameAddress = "127.0.0.1:29703";
    constexpr std::string_view ResizeAddress = "127.0.0.1:29704";
    constexpr std::string_view ChatTabAddress = "127.0.0.1:29509";
    constexpr std::string_view MovedTeamsAddress = "127.0.0.1:29523";
    constexpr std::string_view UnnumberedAddress = "127.0.0.1:29525";
    constexpr std::string_view PlainSpeechAddress = "127.0.0.1:29527";
    constexpr std::string_view RoomAgainPort = "29531";
    constexpr std::string_view CarriedAddress = "127.0.0.1:29560";
    constexpr int32_t Players = 6;
    constexpr int32_t CampaignPlayers = 3;
    constexpr float Frame = 1.0f / 15.0f;
    constexpr int32_t DragFrames = 4;
    /// <summary>How long the art's HD pictures are given to load before a shot.</summary>
    constexpr uint32_t ArtWaitMs = 1500;
    constexpr size_t MostDigits = 7;
    constexpr int32_t TypedPoints = 5000;
    constexpr std::string_view ChatLine = "hello there";
    /// <summary>The text colour of a line to everyone.</summary>
    constexpr int32_t ChatToAll = MCLogChat::ToAllColour;
    /// <summary>WEATHER's row of MATCH OPTIONS' (under its first heading, PLAY).</summary>
    constexpr int32_t WeatherRow = 1;
    constexpr std::string_view RemoveGuest = "Remove Guest from the game? They can't come back for 10 minutes.";
    /// <summary>The campaign's mission the co-op rooms play, and its seats.</summary>
    constexpr int32_t CoopMission = 5;
    constexpr std::array<std::string_view, 3> CoopSeats = {"Fox", "Ironside", "Kestrel"};
    /// <summary>Preferences' DIFFICULTY's words as CLASSIC's co-op room shows them, by its choice.</summary>
    constexpr std::array<std::string_view, MCCoopDifficulties> ClassicDifficulties = {"EASY", "REGULAR", "HARD"};
    constexpr size_t IronsideSeat = 1;
    /// <summary>A key the campaign keeps no seat for.</summary>
    constexpr size_t NewcomerKey = 7;

    /// <summary>The windows the lobby is clicked through at: 4:3 at 1998's size and twice it, 16:9, 21:9, and a scale that
    /// isn't whole.</summary>
    constexpr std::array Windows = {std::pair{640, 480}, std::pair{1280, 960}, std::pair{1920, 1080},
                                    std::pair{3440, 1440}, std::pair{1500, 1000}};

    MCRoomModel& Room()
    {
        return GlobalLog()->Room;
    }

    MCRoomScreen& Screen()
    {
        REQUIRE(RoomScreenShown());
        return *RoomScreen();
    }

    MCRoomClassic::MCSeen Classic()
    {
        const MCOptionalRef<MCRoomClassic> classic = Screen().Classic();
        REQUIRE(classic.has_value());
        return classic->get().Seen();
    }

    /// <summary>REMOVE's question as it stands open; empty with none.</summary>
    std::string RemoveAsked()
    {
        const std::shared_ptr<MCQuestionWindow> question = MCRemadeTest::OnTop<MCQuestionWindow>();
        return question != nullptr ? MCRemadeTest::Words(*question, "heading") : std::string();
    }

    Rml::Element& Find(const std::string& selector)
    {
        const MCOptionalRef<Rml::ElementDocument> document = Screen().Document();
        REQUIRE(document.has_value());
        Rml::Element* element = document->get().QuerySelector(selector);
        REQUIRE(element != nullptr);
        return *element;
    }

    /// <summary>The second line of CLASSIC's MATCH OPTIONS row named <paramref name="name"/>, as the room shows it.</summary>
    std::string OptionLine(std::string_view name)
    {
        Rml::ElementList rows;
        Find("#options").QuerySelectorAll(rows, ".option");

        for (Rml::Element* row : rows)
        {
            const Rml::Element* first = row->QuerySelector(".first");
            const Rml::Element* second = row->QuerySelector(".second");

            if (first != nullptr && second != nullptr && first->GetInnerRML() == name)
            {
                return second->GetInnerRML();
            }
        }

        FAIL(std::format("no MATCH OPTIONS row {}", name));
        return {};
    }

    /// <summary>The middle of a pixel of 0.7.3's room in the window's pixels, <paramref name="right"/>: of the part a wide
    /// window moves right.</summary>
    std::pair<float, float> At(int32_t x, int32_t y, bool right)
    {
        const Rml::Vector2i window = MCRmlFlow::Menus().Menus().Context().GetDimensions();
        const int32_t wide = Classic().Wide;
        const int32_t stageWidth = MCRmlClassic::ScreenWidth + wide;
        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.x, window.y, stageWidth);
        const double stageX = x + 0.5 + (right ? wide : 0);
        return {static_cast<float>(view.X + stageX * view.Width / stageWidth),
                static_cast<float>(view.Y + (y + 0.5) * view.Height / MCRmlClassic::ScreenHeight)};
    }

    struct MCSpot
    {
        int32_t X = 0;
        int32_t Y = 0;
        bool Right = false;
    };

    void Move(MCSpot spot)
    {
        const auto [x, y] = At(spot.X, spot.Y, spot.Right);
        MCScreenInput::PixelMove(x, y, Frame);
    }

    /// <summary>The window's pixels <paramref name="rows"/> of the stage take down from a spot.</summary>
    float StepDown(MCSpot spot, int32_t rows)
    {
        return At(spot.X, spot.Y + rows, spot.Right).second - At(spot.X, spot.Y, spot.Right).second;
    }

    void Click(MCSpot spot, uint8_t button = SDL_BUTTON_LEFT)
    {
        const auto [x, y] = At(spot.X, spot.Y, spot.Right);
        MCScreenInput::PixelMove(x, y, Frame);
        MCScreenInput::PixelButton(button, true, x, y, Frame);
        MCScreenInput::PixelButton(button, false, x, y, Frame);
        Settle();
    }

    void DragPixels(std::pair<float, float> from, std::pair<float, float> to)
    {
        MCScreenInput::PixelMove(from.first, from.second, Frame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, from.first, from.second, Frame);

        for (int32_t step = 1; step <= DragFrames; ++step)
        {
            const float share = static_cast<float>(step) / DragFrames;
            MCScreenInput::PixelMove(from.first + (to.first - from.first) * share,
                                     from.second + (to.second - from.second) * share, Frame);
        }

        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, to.first, to.second, Frame);
        Settle();
    }

    void Drag(MCSpot from, MCSpot to)
    {
        DragPixels(At(from.X, from.Y, from.Right), At(to.X, to.Y, to.Right));
    }

    std::pair<float, float> MiddleOf(Rml::Element& element)
    {
        const Rml::Vector2f at =
            element.GetAbsoluteOffset(Rml::BoxArea::Border) + element.GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
        return {at.x, at.y};
    }

    /// <summary>0.7.3's places: a name on no team, a team's place, MATCH OPTIONS' rows.</summary>
    MCSpot PoolName(int32_t at)
    {
        constexpr int32_t In = 10;
        return {Places::PoolNameLeft + In, Places::PoolNameTop + Places::PoolStep * at + In, false};
    }

    MCSpot TeamPlace(size_t team, int32_t slot)
    {
        constexpr int32_t In = 9;
        return {Places::TeamPlaceLeft[team] + In, Places::TeamPlaceTop + Places::TeamPlaceStep * slot + In, true};
    }

    MCSpot OptionRow(int32_t shown)
    {
        constexpr int32_t In = 5;
        return {OptionPlaces::Left + HeadingLeft + In,
                OptionPlaces::Top + OptionPlaces::RowsTop + shown * OptionPlaces::RowHeight + In, false};
    }

    MCSpot ChatTab()
    {
        return {Places::TabZoneLeft + Places::TabZoneWidth / 2, Places::TabZoneTop + Places::TabZoneHeight / 2, true};
    }

    MCSpot OptionsTab()
    {
        return {Places::TabZoneLeft + Places::TabZoneWidth / 2, Places::TabBehindTop + Places::TabBehindHeight / 2,
                true};
    }

    MCSpot ChatKeys()
    {
        constexpr int32_t In = 40;
        return {Places::BoxLeft + In, Places::BoxTop + MCClassicTokens::ChatBox::Height / 2, false};
    }

    /// <summary>The bar's switch to MODERN.</summary>
    MCSpot StyleSwitchSpot()
    {
        namespace Switch = MCClassicTokens::StyleSwitch;
        return {Switch::RoomLeft + Switch::BoxWidth / 2, Switch::Top + Switch::Height / 2, true};
    }

    MCSpot Points(size_t team)
    {
        constexpr int32_t In = 30;
        return {Places::PointsLeft[team] + In, Places::PointsFillTop + Places::PointsFillHeight / 2, true};
    }

    /// <summary>A team's tech base, by <paramref name="choice"/>: ALL, the Inner Sphere's, the Clans'.</summary>
    MCSpot Tech(size_t team, size_t choice)
    {
        constexpr int32_t In = 8;
        const std::array lefts = {Places::TechAllLeft, Places::TechIsLeft, Places::TechClanLeft};
        return {lefts[choice][team] + In, Places::TechTop + Places::TechHeight / 2, true};
    }

    /// <summary>How far in a small control's corner a press is.</summary>
    constexpr int32_t InCorner = 3;

    MCSpot SpinUp(size_t team)
    {
        return {Places::SpinLeft[team] + InCorner, Places::SpinUpTop + InCorner, true};
    }

    MCSpot SpinDown(size_t team)
    {
        return {Places::SpinLeft[team] + InCorner, Places::SpinDownTop + InCorner, true};
    }

    MCSpot TeamToggle()
    {
        return {Places::BoxLeft + MCClassicTokens::ChatBox::TeamLeft + InCorner, Places::BoxTop + InCorner, false};
    }

    /// <summary>The first player's light.</summary>
    MCSpot FirstLight()
    {
        return {MCClassicTokens::Lights::LightsLeft + InCorner, InCorner, true};
    }

    /// <summary>The chat's scroll bar, <paramref name="down"/> its top (its up arrow).</summary>
    MCSpot ChatBar(int32_t down)
    {
        return {OptionPlaces::Left + Places::ScrollLeft + InCorner, OptionPlaces::Top + Places::HistoryTop + down,
                true};
    }

    /// <summary>The chat's history, <paramref name="down"/> its top.</summary>
    MCSpot History(int32_t down)
    {
        return {OptionPlaces::Left + Places::HistoryLeft + InCorner, OptionPlaces::Top + Places::HistoryTop + down,
                false};
    }

    /// <summary>MATCH OPTIONS' scroll bar's track, <paramref name="down"/> its top.</summary>
    MCSpot OptionTrack(int32_t down)
    {
        return {OptionPlaces::Left + OptionPlaces::ScrollBarLeft + InCorner,
                OptionPlaces::Top + OptionPlaces::RowsTop + down, true};
    }

    MCSpot LoadMap()
    {
        constexpr int32_t In = 8;
        return {Places::LoadMapLeft + Places::LoadMapWidth / 2, Places::LoadMapTop + In, true};
    }

    MCSpot Exit()
    {
        namespace Bar = MCClassicTokens::Campaign;
        constexpr int32_t Along = 60;
        constexpr int32_t In = 8;
        return {Bar::ButtonLeft + Along, Bar::ButtonTop + Bar::ButtonStep + In, false};
    }

    /// <summary>
    /// What a press at a place of 0.7.3's room lands on: the nearest element there that hears anything or has an id, by
    /// both, and how far in it the place is, in the stage's pixels.
    /// </summary>
    struct MCLanding
    {
        std::string On;
        float Left = 0.0f;
        float Top = 0.0f;
    };

    MCLanding LandingOf(MCSpot spot)
    {
        constexpr std::string_view Hears = "data-event-";
        const auto [x, y] = At(spot.X, spot.Y, spot.Right);

        for (Rml::Element* at = MCRmlFlow::Menus().Menus().Context().GetElementAtPoint({x, y}); at != nullptr;
             at = at->GetParentNode())
        {
            std::string heard;

            for (const auto& [name, value] : at->GetAttributes())
            {
                if (name.starts_with(Hears))
                {
                    heard += std::format(" {}={}", name, value.Get<Rml::String>());
                }
            }

            if (!heard.empty() || !at->GetId().empty())
            {
                const Rml::Vector2f place = at->GetAbsoluteOffset(Rml::BoxArea::Border);
                return {.On = std::format("{}#{}{}", at->GetTagName(), at->GetId(), heard),
                        .Left = static_cast<float>(spot.X + (spot.Right ? Classic().Wide : 0)) - place.x,
                        .Top = static_cast<float>(spot.Y) - place.y};
            }
        }

        return {.On = "nothing"};
    }

    /// <summary>
    /// The room's controls by name, each at its place, with a player on each team as <see cref="DoRoomActions"/> leaves
    /// it: those shown whichever tab is in front, then the chat's own, or MATCH OPTIONS' with <paramref name="options"/>.
    /// </summary>
    std::vector<std::pair<std::string, MCSpot>> Controls(bool options)
    {
        std::vector<std::pair<std::string, MCSpot>> controls{
            {"the PLAYER LIST", PoolName(0)},    {"LOAD MAP", LoadMap()},
            {"EXIT MULTIPLAYER", Exit()},        {"the style's switch", StyleSwitchSpot()},
            {"the chat's box", ChatKeys()},      {"TEAM", TeamToggle()},
            {"the first light", FirstLight()},   {"the chat's tab", ChatTab()},
            {"MATCH OPTIONS' tab", OptionsTab()}};

        for (const size_t team : {size_t{0}, size_t{1}})
        {
            controls.emplace_back(std::format("team {}'s RP", team + 1), Points(team));
            controls.emplace_back(std::format("team {}'s RP up", team + 1), SpinUp(team));
            controls.emplace_back(std::format("team {}'s RP down", team + 1), SpinDown(team));

            for (const size_t choice : {size_t{0}, size_t{1}, size_t{2}})
            {
                controls.emplace_back(std::format("team {}'s tech base {}", team + 1, choice), Tech(team, choice));
            }

            for (int32_t slot = 0; slot < Players / 2; ++slot)
            {
                controls.emplace_back(std::format("team {}'s place {}", team + 1, slot + 1), TeamPlace(team, slot));
            }
        }

        if (!options)
        {
            controls.emplace_back("the chat's up arrow", ChatBar(InCorner));
            controls.emplace_back("the chat's history", History(InCorner));
            return controls;
        }

        for (int32_t row = 0; row < OptionPlaces::VisibleRows; ++row)
        {
            controls.emplace_back(std::format("MATCH OPTIONS' row {}", row + 1), OptionRow(row));
        }

        controls.emplace_back("MATCH OPTIONS' scroll bar", OptionTrack(InCorner));
        return controls;
    }

    std::map<std::string, MCLanding> Landings(bool options)
    {
        std::map<std::string, MCLanding> landings;

        for (const auto& [name, spot] : Controls(options))
        {
            landings.emplace(name, LandingOf(spot));
        }

        return landings;
    }

    /// <summary>Each control where it was in the stage, and a press at its place landing on it, as in <paramref name="as"/>.</summary>
    void CheckLandings(const std::map<std::string, MCLanding>& as, bool options)
    {
        // An element's edge on the stage, a pixel's rounding either way.
        constexpr float Rounding = 1.0f;

        for (const auto& [name, landing] : Landings(options))
        {
            const MCTest::Scope control(name);
            const MCLanding& was = as.at(name);
            CHECK_EQ(landing.On, was.On);
            CHECK(std::abs(landing.Left - was.Left) <= Rounding);
            CHECK(std::abs(landing.Top - was.Top) <= Rounding);
        }
    }

    int8_t TeamOf(uint32_t id)
    {
        const std::vector<MCRoomModel::MCPlayer> players = Room().Players();
        const auto found = std::ranges::find(players, id, &MCRoomModel::MCPlayer::Id);
        REQUIRE(found != players.end());
        return found->Team;
    }

    int32_t OptionChoice(int32_t row)
    {
        ReadMatchOptions();
        return MatchOptionNow(row).Choice;
    }

    /// <summary>Whether the chat's newest lines have <paramref name="text"/>.</summary>
    bool Said(std::string_view text)
    {
        const std::vector<std::string> chat = Screen().Seen().Chat;
        return std::ranges::any_of(chat, [text](const std::string& line) { return line.ends_with(text); });
    }

    /// <summary>
    /// The room's actions, each done in the skin shown (the remade room's by its elements, 0.7.3's at its places), with
    /// what they leave in the room the same; <paramref name="between"/>, if any, done after each one's press, before what
    /// it left is looked at.
    /// </summary>
    void DoRoomActions(uint32_t host, uint32_t guest, const std::function<void()>& between = {})
    {
        const auto act = [&between](const std::function<void()>& remade, const std::function<void()>& its)
        {
            Screen().Classic().has_value() ? its() : remade();
            Settle();

            if (between)
            {
                between();
            }
        };

        // The host on team 1, back to the players on no team, and on it again; then the guest on team 2.
        const auto card = [](uint32_t id) { return std::format("[data-remove=\"{}\"]", id); };
        const auto hostTo1 = [&]
        {
            act([&] { MCTestGuest::RealClickOn(Find("#pool .person.me .button")); },
                [&] { Drag(PoolName(0), TeamPlace(0, 0)); });
        };

        hostTo1();
        CHECK_EQ(TeamOf(host), MCRoomModel::Team1);
        act([&] { DragPixels(MiddleOf(Find(".in-team.me .name")), MiddleOf(Find("#pool .pool-head"))); },
            [&] { Drag(TeamPlace(0, 0), PoolName(3)); });
        CHECK_EQ(TeamOf(host), MCRoomModel::NoTeam);
        hostTo1();
        act([&] { MCTestGuest::RealClickOn(Find(card(guest) + " .button:last-child")); },
            [&] { Drag(PoolName(0), TeamPlace(1, 0)); });
        CHECK_EQ(TeamOf(guest), MCRoomModel::Team2);

        // Team 1's tech base and points, typed.
        for (const int8_t tech : {MCRoomModel::All, MCRoomModel::Clan, MCRoomModel::InnerSphere})
        {
            const int choice = tech == MCRoomModel::All ? 0 : tech == MCRoomModel::InnerSphere ? 1 : 2;
            act([&] { MCTestGuest::RealClickOn(*Find("#tech1").GetChild(choice)); },
                [&] { Click(Tech(0, static_cast<size_t>(choice))); });
            CHECK_EQ(Room().TechBase(MCRoomModel::Team1), tech);
        }

        act([&] { MCTestGuest::RealClickOn(Find("#points1")); }, [&] { Click(Points(0)); });

        // A click selects MODERN's figure; 0.7.3's box types on at its end, so it's emptied first.
        if (Screen().Classic().has_value())
        {
            MCScreenInput::RealKey(SDL_SCANCODE_END);

            for (size_t digit = 0; digit < MostDigits; ++digit)
            {
                MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
            }
        }

        MCTestGuest::RealType(std::to_string(TypedPoints));

        Settle();
        CHECK_EQ(Room().Points(MCRoomModel::Team1), TypedPoints);

        // The chat, its box clicked with the keys still in the points' box.
        const std::string line = std::format("{} {}", ChatLine, SDL_GetTicksNS());
        act([&] { MCTestGuest::RealClickOn(Find("#say")); }, [&] { Click(ChatKeys()); });
        MCTestGuest::RealType(line);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        Settle();
        CHECK_EQ(Room().Points(MCRoomModel::Team1), TypedPoints);
        CHECK(Said(line));

        // MATCH OPTIONS' WEATHER a choice on and back.
        const int32_t weather = OptionChoice(WeatherRow);
        act(
            [&]
            {
                MCTestGuest::RealClickOn(Find("#view-options"));
                Settle();
                MatchOptionsWindow()->ShowTab(MCMatchOptionsWindow::MCTab::Play);
                MCMatchOptionsWindow::Step(WeatherRow, 1);
            },
            [&]
            {
                Click(OptionsTab());
                Click(OptionRow(WeatherRow));
            });
        CHECK_EQ(OptionChoice(WeatherRow), weather + 1);
        act(
            [&]
            {
                MCMatchOptionsWindow::Step(WeatherRow, -1);

                // Its window shut by Escape where this look opened it: one F7 brought from CLASSIC's tab comes up shut
                // (the user's, 13 Dec), and Escape there would leave the room.
                if (MatchOptionsWindowShown())
                {
                    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
                }
            },
            [&]
            {
                Click(OptionRow(WeatherRow), SDL_BUTTON_RIGHT);
                Click(ChatTab());
            });
        CHECK_EQ(OptionChoice(WeatherRow), weather);

        // CHOOSE MAP over the room, and REMOVE's question on the guest, each left by Escape.
        act([&] { MCTestGuest::RealClickOn(Find("#choose-map")); }, [&] { Click(LoadMap()); });
        CHECK(ChooseMapWindowShown());
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Settle();
        CHECK(!ChooseMapWindowShown());
        act([&] { MCTestGuest::RealClickOn(Find(card(guest)), SDL_BUTTON_RIGHT); },
            [&] { Click(TeamPlace(1, 0), SDL_BUTTON_RIGHT); });
        CHECK_EQ(RemoveAsked(), std::string(RemoveGuest));
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Settle();
        CHECK_EQ(RemoveAsked(), std::string());
    }

    /// <summary>A guest whose game has all this one's rules, in the room at <paramref name="address"/>.</summary>
    std::unique_ptr<Guest> JoinRoom(std::string_view address, std::string_view name,
                                    uint32_t features = MCMatchFeature::Supported)
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        auto guest = std::make_unique<Guest>(std::string(name), MCMatchRule::Supported);
        guest->SayItHas(features);
        guest->VerifyMessages();

        if (MCCoopSession::Current().has_value())
        {
            guest->AnswerFiles(MCMissionDataHash(Room().MissionFile));
        }

        REQUIRE(guest->Join(*manager.DirectPlay, address));
        REQUIRE(SettleUntil([&guest] { return MCTestGuest::RoomShows(guest->Id()); }));
        REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, guest->Id()));
        guest->SendRules(manager.MyPlayerID, MCMatchRule::Supported, features);
        Settle();
        return guest;
    }

    /// <summary>With --hd-pack, its HD art, as the pictures are judged.</summary>
    void AttachArt()
    {
        if (const std::optional<std::string_view> pack = MCTest::Option("hd-pack"); pack.has_value())
        {
            GHdArt = 1;
            MCHdArt::SetPackFolder(std::filesystem::absolute(std::filesystem::path(*pack)));
            GlobalLog()->AttachHdArt();
            MCRmlFlow::Menus();
        }
    }

    void HostRoom(std::string_view address, bool classic, int32_t players = Players,
                  const std::function<void()>& afterBoot = {}, std::string_view host = HostName,
                  std::string_view game = GameName)
    {
        MCTestGame::BootOptions.MenusStyle = classic ? MCInterfaceStyle::Classic : MCInterfaceStyle::Modern;
        REQUIRE(MCTestGame::StartLogistics(afterBoot));
        AttachArt();
        MCTestGuest::OpenLan();
        REQUIRE(MultiPlayer() != nullptr);
        MultiPlayer()->SessionManager->ConnectTcp(address);
        MCTestGuest::HostOnLan(host, game, players);
        Settle();
        REQUIRE(MultiPlayer()->SessionManager->DirectPlay != nullptr);
        REQUIRE(RoomScreenShown());
        REQUIRE_EQ(Screen().Classic().has_value(), classic);
    }

    void SetWindow(int32_t width, int32_t height)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), width, height));
        Settle();
    }

    /// <summary>What only 0.7.3's room has: its lists, scroll bars, spinners, tabs, TEAM and lights, by the mouse.</summary>
    void ClickClassicOwn()
    {
        // The lists and the points are read as the model has them.
        const int32_t points = Room().Points(MCRoomModel::Team1);
        constexpr int32_t Step = 1000;
        // Down a list, its rows above and below the point.
        constexpr int32_t Middle = 60;
        Click(SpinUp(0));
        CHECK_EQ(Room().Points(MCRoomModel::Team1), points + Step);
        Click(SpinDown(0));
        CHECK_EQ(Room().Points(MCRoomModel::Team1), points);

        // TEAM in and out; the light names its player on the ticker.
        const MCSpot team = TeamToggle();
        const bool toTeam = Classic().TeamChat;
        Click(team);
        CHECK_EQ(Classic().TeamChat, !toTeam);
        Click(team);
        CHECK_EQ(Classic().TeamChat, toTeam);
        Move(FirstLight());
        Settle();
        CHECK_EQ(Classic().Ticker, std::string(HostName));

        // The chat's scroll bar: its arrows, its slider dragged past the top and past the foot, the wheel over the
        // history.
        constexpr int32_t FarOff = 100;
        // In the slider from its top or its foot, past the pixel its place is rounded by.
        constexpr int32_t OnSlider = MCClassicTokens::Scroll::ArrowHeight + 10;
        const int32_t end = Classic().ChatOffset;
        Click(ChatBar(InCorner));
        const int32_t up = Classic().ChatOffset;
        CHECK(up < end);
        Click(ChatBar(Places::HistoryShown - InCorner));
        CHECK(Classic().ChatOffset > up);
        Drag(ChatBar(Places::HistoryShown - OnSlider), ChatBar(-FarOff));
        CHECK_EQ(Classic().ChatOffset, 0);
        Drag(ChatBar(OnSlider), ChatBar(Places::HistoryShown + FarOff));
        CHECK_EQ(Classic().ChatOffset, end);
        Click(ChatBar(InCorner));
        CHECK(Classic().ChatOffset < end);
        Move(History(InCorner));
        MCScreenInput::RealWheel(-Players);
        Settle();
        CHECK_EQ(Classic().ChatOffset, end);
        const MCSpot chat = History(Middle);
        MCClassicStage::CheckScrolls(At(chat.X, chat.Y, chat.Right), StepDown(chat, 1),
                                     [] { return Classic().ChatOffset; });

        // MATCH OPTIONS: every option a choice on by a press and back by the right button, the wheel bringing each up.
        Click(OptionsTab());
        REQUIRE(Classic().OptionsFront);
        const auto rows = static_cast<int32_t>(MatchOptionRows().size());

        for (int32_t row = 0; row < rows; ++row)
        {
            if (MatchOptionRows()[static_cast<size_t>(row)].IsHeading())
            {
                continue;
            }

            Move(OptionRow(0));

            while (Classic().FirstOption + OptionPlaces::VisibleRows <= row)
            {
                const int32_t first = Classic().FirstOption;
                MCScreenInput::RealWheel(-1);
                Settle();
                REQUIRE_EQ(Classic().FirstOption, first + 1);
            }

            const MCTest::Scope option(std::string(MatchOptionRows()[static_cast<size_t>(row)].Label));
            const MCSpot spot = OptionRow(row - Classic().FirstOption);
            const int32_t choice = OptionChoice(row);
            const auto count = static_cast<int32_t>(MatchOptionNow(row).Offered.size());
            Click(spot);
            CHECK_EQ(OptionChoice(row), (choice + 1) % count);
            Click(spot, SDL_BUTTON_RIGHT);
            CHECK_EQ(OptionChoice(row), choice);
        }

        // Its thumb dragged to the top and the foot, and its track pressed over and under it.
        const int32_t most = Classic().OptionSlots - OptionPlaces::VisibleRows;
        REQUIRE(most > 0);
        {
            // Scrolled every way, its options left as they were (a press on a row steps its option).
            const auto choices = [rows]
            {
                std::vector<int32_t> now;

                for (int32_t row = 0; row < rows; ++row)
                {
                    now.push_back(MatchOptionRows()[static_cast<size_t>(row)].IsHeading() ? 0 : OptionChoice(row));
                }

                return now;
            };

            const std::vector<int32_t> before = choices();
            const MCSpot row = OptionRow(OptionPlaces::VisibleRows / 2);
            MCClassicStage::CheckScrolls(At(row.X, row.Y, row.Right), StepDown(row, OptionPlaces::RowHeight),
                                         [] { return Classic().FirstOption; });
            CHECK(choices() == before);
        }

        CHECK_EQ(Classic().FirstOption, most);
        const MCSpot top = OptionTrack(InCorner);
        const MCSpot foot = OptionTrack(OptionPlaces::TrackHeight - InCorner);
        Drag(foot, OptionTrack(-FarOff / 2));
        CHECK_EQ(Classic().FirstOption, 0);
        Drag(top, OptionTrack(OptionPlaces::TrackHeight + FarOff));
        CHECK_EQ(Classic().FirstOption, most);
        Click(top);
        CHECK_EQ(Classic().FirstOption, std::max(most - OptionPlaces::VisibleRows, 0));
        Click(foot);
        CHECK_EQ(Classic().FirstOption, most);
        MCScreenInput::RealWheel(rows);
        Settle();
        CHECK_EQ(Classic().FirstOption, 0);
        Click(ChatTab());
        CHECK(!Classic().OptionsFront);
    }

    std::optional<std::filesystem::path> ShotsFolder()
    {
        const std::optional<std::string_view> folder = MCTest::Option("classic-room-shots");
        return folder.has_value() ? std::optional(std::filesystem::path(*folder)) : std::nullopt;
    }

    /// <summary>The lobby as it stands, at 4:3, 16:9 and 21:9, when --classic-room-shots asks.</summary>
    /// <param name="overSwitch">The mouse over the bar's switch to MODERN; else out of the way.</param>
    void ShootAtEachShape(std::string_view name, bool overSwitch = false)
    {
        const std::optional<std::filesystem::path> folder = ShotsFolder();

        if (!folder.has_value())
        {
            return;
        }

        std::filesystem::create_directories(*folder);

        for (const auto& [shape, width, height] :
             {std::tuple{"4x3", 1280, 960}, std::tuple{"16x9", 1920, 1080}, std::tuple{"21x9", 2580, 1080}})
        {
            SetWindow(width, height);
            // The menus' art as HD ART and the window choose it, read again for the new window.
            MCRmlFlow::Menus();
            MCScreenInput::PixelMove(0.0f, 0.0f, Frame);
            SDL_Delay(ArtWaitMs);
            Settle();

            if (overSwitch)
            {
                Move(StyleSwitchSpot());
                Settle();
            }

            CHECK(MCTestGame::SaveWholeWindow(*folder / std::format("{} {}.png", name, shape)));
        }
    }
}

/// <summary>Port-only (SPEC-menus.md's INTERFACE STYLE): the room's actions in the remade skin, as 0.7.3's next do them.</summary>
TEST_CASE_ISOLATED("game: the room's actions by the mouse and keys leave the room the same, the remade skin's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(RemadeAddress, false);
    const std::unique_ptr<Guest> guest = JoinRoom(RemadeAddress, GuestName);
    DoRoomActions(MultiPlayer()->SessionManager->MyPlayerID, guest->Id());
}

/// <summary>
/// Port-only (CLASSIC): 0.7.3's room: the actions the remade skin's test does, and all it has of its own (its spinners,
/// TEAM, lights, both scroll bars, every match option stepped both ways), at the last of its window sizes. At every size,
/// each of its controls is where it was on the stage and under a press at its place, and a click and a drag of the mouse
/// do what they did (every action again at each took 150 s more of the suite's processor time); then EXIT MULTIPLAYER.
/// </summary>
TEST_CASE_ISOLATED("game: the room's actions by the mouse and keys leave the room the same, CLASSIC's at every window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(ClassicAddress, true);
    const std::unique_ptr<Guest> guest = JoinRoom(ClassicAddress, GuestName);
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    // Wider than 1998's and at a scale that isn't whole: a press or a drag read in the window's pixels, not the stage's,
    // goes wrong here, and never at 640x480, where they're the same.
    const auto [playedWidth, playedHeight] = Windows.back();
    SetWindow(playedWidth, playedHeight);
    DoRoomActions(host, guest->Id());
    // TEAM needs someone else on the host's team; then the guest where the actions left them.
    const MCTeamPlace left = Room().PlaceOf(guest->Id());
    Screen().Drop(guest->Id(), MCRoomModel::Team1, 1);
    Settle();
    ClickClassicOwn();
    Screen().Drop(guest->Id(), left.Team, left.Slot);
    Settle();
    const std::map<std::string, MCLanding> chatFront = Landings(false);
    Click(OptionsTab());
    REQUIRE(Classic().OptionsFront);
    const std::map<std::string, MCLanding> optionsFront = Landings(true);
    Click(ChatTab());
    CHECK(!Classic().OptionsFront);

    for (const auto& [width, height] : Windows)
    {
        const MCTest::Scope window(std::format("{}x{}", width, height));
        SetWindow(width, height);
        CHECK_EQ(Classic().Wide, MCRmlClassic::FillingWidth(width, height) - MCRmlClassic::ScreenWidth);
        CheckLandings(chatFront, false);
        Click(OptionsTab());
        CHECK(Classic().OptionsFront);
        CheckLandings(optionsFront, true);
        Click(ChatTab());
        CHECK(!Classic().OptionsFront);
        Drag(TeamPlace(0, 0), PoolName(1));
        CHECK_EQ(TeamOf(host), MCRoomModel::NoTeam);
        Drag(PoolName(0), TeamPlace(0, 0));
        CHECK_EQ(TeamOf(host), MCRoomModel::Team1);
    }

    Click(Exit());
    CHECK(SettleUntil([] { return !RoomScreenShown(); }));
}

namespace
{
    /// <summary>The menus' style switched by its key: the room now in the other.</summary>
    void SwitchStyle()
    {
        const bool classic = Screen().Classic().has_value();
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK_EQ(Screen().Classic().has_value(), !classic);
        CHECK_EQ(MCMenusStyle::Classic(), !classic);
    }

    std::string SayTyped()
    {
        const auto* box = dynamic_cast<const Rml::ElementFormControlInput*>(&Find("#say"));
        REQUIRE(box != nullptr);
        return box->GetValue();
    }

    /// <summary>MODERN's chat switch's choices: TEAM, then ALL.</summary>
    constexpr int ModernTeamChoice = 0;
    constexpr int ModernAllChoice = 1;

    /// <summary>Whether the chat's TEAM is on, in the look shown.</summary>
    bool TeamOn()
    {
        return Screen().Classic().has_value() ? Classic().TeamChat : MCRmlKit::Choice(Find("#to")) == ModernTeamChoice;
    }

    /// <summary><paramref name="text"/> typed in the chat's box, not sent, its TEAM <paramref name="toTeam"/>.</summary>
    void TypeInChat(std::string_view text, bool toTeam)
    {
        const bool classic = Screen().Classic().has_value();

        if (TeamOn() != toTeam)
        {
            classic ? Click(TeamToggle())
                    : MCTestGuest::RealClickOn(*Find("#to").GetChild(toTeam ? ModernTeamChoice : ModernAllChoice));
        }

        REQUIRE_EQ(TeamOn(), toTeam);
        classic ? Click(ChatKeys()) : MCTestGuest::RealClickOn(Find("#say"));
        MCTestGuest::RealType(text);
        Settle();
        REQUIRE_EQ(SayTyped(), std::string(text));
    }

    /// <summary>Runs <paramref name="act"/> in CLASSIC's room, then in MODERN's.</summary>
    void InEachLook(const std::function<void()>& act)
    {
        for (const bool classic : {true, false})
        {
            const MCTest::Scope look(classic ? "CLASSIC" : "MODERN");

            if (Screen().Classic().has_value() != classic)
            {
                SwitchStyle();
            }

            act();
        }
    }

    constexpr std::array Shapes = {std::pair{1280, 960}, std::pair{1920, 1080}, std::pair{3440, 1440}};

    /// <summary>A point of a CLASSIC chooser's stage in the window's pixels.</summary>
    std::pair<float, float> OnChooser(int32_t x, int32_t y)
    {
        const Rml::Vector2i window = MCRmlFlow::Menus().Menus().Context().GetDimensions();
        const int32_t stage = MCRmlClassic::FillingWidth(window.x, window.y);
        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(window.x, window.y, stage);
        const float scale = static_cast<float>(view.Height) / MCRmlClassic::ScreenHeight;
        return {static_cast<float>(view.X) + static_cast<float>(x) * scale,
                static_cast<float>(view.Y) + static_cast<float>(y) * scale};
    }

    /// <summary>A row of the LOAD MAP window's list clicked in the window's pixels.</summary>
    void ClickRow(const MCChooserClassic& classic, int32_t row)
    {
        const auto [x, y] = classic.PointOf(row);
        const auto [left, top] = OnChooser(x, y);
        MCScreenInput::PixelMove(left, top, Frame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, left, top, Frame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, left, top, Frame);
    }

    /// <summary>The middle of the list's scroll bar, <paramref name="y"/> down the list's pane.</summary>
    std::pair<float, float> OnListBar(const MCChooserClassic& classic, int32_t y)
    {
        namespace Chooser = MCClassicTokens::Chooser;
        return OnChooser(classic.Seen().Left + Chooser::PaneLeft + Chooser::PaneWidth -
                             MCClassicTokens::Scroll::SliderWidth / 2,
                         Chooser::PaneTop + y);
    }

    /// <summary>
    /// What the grown box says of the one picked: its name on GAME LIST's line, AUTHOR's field and the one beside it, each
    /// checked to show whole (a window's document, its words as RmlUi keeps them).
    /// </summary>
    std::array<std::string, 3> PickSaid(const MCOptionalRef<Rml::ElementDocument>& document)
    {
        REQUIRE(document.has_value());
        Rml::Element* name = document->get().GetElementById("pick-name");
        Rml::ElementList fields;
        document->get().GetElementsByClassName(fields, "pick-field");
        REQUIRE(name != nullptr);
        REQUIRE_EQ(fields.size(), size_t{2});
        std::array<std::string, 3> said;
        const std::array<Rml::Element*, 3> places = {name, fields[0]->GetFirstChild(), fields[1]->GetFirstChild()};

        for (size_t at = 0; at < places.size(); ++at)
        {
            REQUIRE(places[at] != nullptr);
            said[at] = places[at]->GetInnerRML();
            const MCTest::Scope words(said[at]);
            const float room =
                at == 0 ? name->GetClientWidth()
                        : fields[at - 1]->GetClientWidth() - static_cast<float>(MCClassicTokens::Chooser::BoxInset);
            CHECK(places[at]->GetScrollWidth() <= room);
        }

        return said;
    }

    /// <summary>Whether MODERN's CHOOSE MAP shows the map picked: its row whole in the list as scrolled.</summary>
    bool PickedInView(MCChooseMapWindow& choose)
    {
        const MCOptionalRef<Rml::ElementDocument> document = choose.Document();
        REQUIRE(document.has_value());
        Rml::Element* list = document->get().GetElementById("list");
        REQUIRE(list != nullptr);
        Rml::ElementList rows;
        list->GetElementsByClassName(rows, "list-row");
        std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });
        REQUIRE(static_cast<size_t>(choose.Picked()) < rows.size());
        Rml::Element& row = *rows[static_cast<size_t>(choose.Picked())];
        constexpr float Rounding = 1.0f;
        const float top =
            row.GetAbsoluteOffset(Rml::BoxArea::Border).y - list->GetAbsoluteOffset(Rml::BoxArea::Border).y;
        return top >= -Rounding &&
               top + row.GetBox().GetSize(Rml::BoxArea::Border).y <= list->GetClientHeight() + Rounding;
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE; you, 12 Dec: "a simple button or keyboard which switches between view
/// modes"): the room's actions with the style switched after each one's press, at 4:3, 16:9 and 21:9: what each leaves is
/// the same (a team, the points typed, the chat, MATCH OPTIONS' window or tab, CHOOSE MAP over the room); REMOVE's
/// question holds the style until it's answered. Then a chat line switched away from as it's typed: its words, its caret,
/// TEAM and the keys stay, and Enter sends it whole; one not sent goes with its TEAM as the room's match starts. The
/// choice is kept in the settings; the battle's stays CLASSIC.
/// </summary>
TEST_CASE_ISOLATED("game: F7 switches the room between CLASSIC and MODERN mid-way, everything in it as it stood")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(SwitchAddress, true);
    const std::unique_ptr<Guest> guest = JoinRoom(SwitchAddress, GuestName);
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const auto between = []
    {
        if (RemoveAsked().empty())
        {
            SwitchStyle();
            return;
        }

        const bool classic = Screen().Classic().has_value();
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK_EQ(Screen().Classic().has_value(), classic);
    };

    for (const auto& [width, height] : Shapes)
    {
        const MCTest::Scope window(std::format("{}x{}", width, height));
        SetWindow(width, height);

        for (const uint32_t player : {host, guest->Id()})
        {
            Screen().Drop(player, MCRoomModel::NoTeam, 0);
        }

        Settle();

        // From each style, so every action is done in both.
        for (const bool classic : {true, false})
        {
            const MCTest::Scope from(classic ? "from CLASSIC" : "from MODERN");

            if (Screen().Classic().has_value() != classic)
            {
                SwitchStyle();
            }

            for (const uint32_t player : {host, guest->Id()})
            {
                Screen().Drop(player, MCRoomModel::NoTeam, 0);
            }

            Settle();
            DoRoomActions(host, guest->Id(), between);
        }
    }

    if (!Screen().Classic().has_value())
    {
        SwitchStyle();
    }

    // Half a line to the team, then the key; the rest typed on; back by the key, and sent. The chat's tab in front first:
    // MATCH OPTIONS' stays in front over a switch to MODERN and back that never opened its window.
    if (Classic().OptionsFront)
    {
        Click(ChatTab());
    }

    Screen().PressJoin(host, MCRoomModel::Team1);
    Screen().Drop(guest->Id(), MCRoomModel::Team1, 1);
    Settle();
    constexpr int32_t In = 3;
    Click({Places::BoxLeft + MCClassicTokens::ChatBox::TeamLeft + In, Places::BoxTop + In, false});
    REQUIRE(Classic().TeamChat);
    Click(ChatKeys());
    MCTestGuest::RealType("half a ");
    SwitchStyle();
    REQUIRE(!Screen().Classic().has_value());
    CHECK_EQ(SayTyped(), std::string("half a "));
    MCTestGuest::RealType("line");
    Settle();
    CHECK_EQ(SayTyped(), std::string("half a line"));
    SwitchStyle();
    CHECK(Classic().TeamChat);
    CHECK_EQ(SayTyped(), std::string("half a line"));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Settle();
    CHECK(Said("half a line"));
    CHECK_EQ(SayTyped(), std::string());

    // Half a line to the team again, and the room's match starts (MCLogistics::InitializeMultiplayer): it goes with its
    // TEAM, for the next match's teams may be others.
    Click(ChatKeys());
    MCTestGuest::RealType("half a ");
    Settle();
    REQUIRE_EQ(SayTyped(), std::string("half a "));
    REQUIRE(Classic().TeamChat);
    MultiPlayer()->Chat.StartMatch();
    Settle();
    CHECK_EQ(SayTyped(), std::string());
    CHECK(!Classic().TeamChat);

    // CLASSIC's: the red help line says what it does, whole, while the mouse is on it; a click switches, and the line is
    // clear on the way back.
    for (const auto& [width, height] : Shapes)
    {
        SetWindow(width, height);
        Move(StyleSwitchSpot());
        Settle();
        CHECK_EQ(Classic().Help, std::string(MCClassicTokens::StyleSwitch::Help));
        MCScreenInput::PixelMove(0.0f, 0.0f, Frame);
        Settle();
        CHECK(Classic().Help.empty());
        Click(StyleSwitchSpot());
        REQUIRE(!Screen().Classic().has_value());
        MCScreenInput::PixelMove(0.0f, 0.0f, Frame);
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK(Classic().Help.empty());
    }

    // MODERN's button, which takes the keys from the line (it goes on in CLASSIC), then the battle's own style untouched.
    SwitchStyle();
    MCTestGuest::RealType("and more");
    MCTestGuest::RealClickOn(Find("#style-button"));
    Settle();
    CHECK(Screen().Classic().has_value());
    CHECK_EQ(SayTyped(), std::string("and more"));
    MCTestGuest::RealType("!");
    Settle();
    CHECK_EQ(SayTyped(), std::string("and more!"));
    CHECK(InterfaceStyle() == MCInterfaceStyle::Classic);
    SwitchStyle();
    FinishPrefsWrites();
    std::ifstream prefs(MCTestGame::PrefsPath());
    const std::string saved((std::istreambuf_iterator<char>(prefs)), std::istreambuf_iterator<char>());
    CHECK(saved.contains("MenusStyle=1"));
    CHECK(!saved.contains("InterfaceStyle"));
}

/// <summary>
/// Port fix (Redux HD): a line typed for the player's team and not sent is that team's alone: the host taking its player
/// off the team, or putting them on the other, empties the box and its TEAM together, as a match's start does, whether
/// Enter comes after or in the same moment, or the whole line comes in the frame of the move (a slow one), TEAM picked in
/// it too: it meant the team shown then. A line for all stays, and TEAM with nothing typed. One said before this game knows
/// its team's group goes to the team all the same. Red before: the words stayed, and Enter said them to everyone, or to the
/// other team.
/// </summary>
TEST_CASE_ISOLATED("game: a line typed for the team goes to nobody once its player has left that team, in both looks")
{
    enum class MCWay
    {
        SeenFirst,
        EnterAtOnce,
        TypedInItsFrame
    };

    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(MovedTeamsAddress, true);
    const std::unique_ptr<Guest> guest = JoinRoom(MovedTeamsAddress, GuestName);
    guest->Watch(MCMPMessageType::Chat);
    // Someone else on each team, for its TEAM; the guest on neither.
    const std::unique_ptr<Guest> first = MCTestGuest::JoinOnTeam("CAL", MovedTeamsAddress, MCRoomModel::Team1, 1);
    const std::unique_ptr<Guest> second = MCTestGuest::JoinOnTeam("DAN", MovedTeamsAddress, MCRoomModel::Team2, 1);
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    const std::vector<MCLogChat::HistoryLine>& said = MultiPlayer()->Chat.Lines;
    const auto moveTo = [host](int8_t team)
    {
        if (team == MCRoomModel::NoTeam)
        {
            Screen().Drop(host, MCRoomModel::NoTeam, 0);
        }
        else
        {
            Screen().PressJoin(host, team);
        }
    };

    InEachLook(
        [&]
        {
            for (const int8_t team : {MCRoomModel::NoTeam, MCRoomModel::Team2})
            {
                for (const auto& [way, name] :
                     {std::pair{MCWay::SeenFirst, "seen first"}, std::pair{MCWay::EnterAtOnce, "Enter at once"},
                      std::pair{MCWay::TypedInItsFrame, "typed in its frame"}})
                {
                    const MCTest::Scope scope(
                        std::format("{}, {}", team == MCRoomModel::NoTeam ? "off it" : "on the other", name));
                    constexpr std::string_view Line = "Flank left";
                    moveTo(MCRoomModel::Team1);
                    Settle();
                    TypeInChat(way == MCWay::TypedInItsFrame ? std::string_view() : Line, true);
                    const size_t lines = said.size();
                    moveTo(team);

                    if (way == MCWay::TypedInItsFrame)
                    {
                        MCTestGuest::SendText(Line);
                    }

                    if (way != MCWay::SeenFirst)
                    {
                        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
                    }

                    Settle();
                    CHECK_EQ(SayTyped(), std::string());
                    CHECK(!TeamOn());
                    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
                    Settle();
                    CHECK_EQ(said.size(), lines);

                    // (For the next way round, whatever this one left.)
                    if (!SayTyped().empty())
                    {
                        MultiPlayer()->Chat.StartMatch();
                        Settle();
                    }
                }
            }

            // TEAM picked, and the line typed, in the frame of the move: a frame before it, TEAM was off.
            for (const int8_t team : {MCRoomModel::NoTeam, MCRoomModel::Team2})
            {
                moveTo(MCRoomModel::Team1);
                MCChatView view;
                CHECK(!view.TeamLeft(false, false));
                moveTo(team);
                CHECK(view.TeamLeft(true, true));
                CHECK(!view.TeamLeft(true, true));
            }

            // Nothing typed: TEAM stays, for the team the player is on now.
            moveTo(MCRoomModel::Team1);
            Settle();
            TypeInChat("", true);
            moveTo(MCRoomModel::Team2);
            Settle();
            CHECK(TeamOn());

            // For all: it goes on.
            TypeInChat("Good luck", false);
            moveTo(MCRoomModel::NoTeam);
            Settle();
            CHECK_EQ(SayTyped(), std::string("Good luck"));
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            Settle();
            CHECK(Said("Good luck"));

            // Said as a room's next session has its teams but not yet their groups: to the team, which the room shows.
            moveTo(MCRoomModel::Team1);
            Settle();
            const uint32_t group = std::exchange(MultiPlayer()->HomeTeamGroupID, 0u);
            TypeInChat("Same plan", true);
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            Settle();
            MultiPlayer()->HomeTeamGroupID = group;
            CHECK(SayTyped().empty());
            CHECK(TeamOn());
            CHECK(MCChatView::ReadLine(said.back()).Team);
        });

    REQUIRE(SettleUntil([&guest] { return guest->ChatHeard().size() >= 2; }));
    Settle();
    CHECK_EQ(guest->ChatHeard(), (std::vector<std::string>{"Good luck", "Good luck"}));
}

/// <summary>
/// Port fix (Redux HD): a guest's room opens again under it as its host goes and another's game hosts it: everyone is on
/// no team until the new host's places come. A line typed for the team goes to nobody meanwhile, and its box is empty;
/// one for all stays. Red before: TEAM turned to ALL with the words still there, for Enter to say to everyone.
/// </summary>
TEST_CASE_ISOLATED("game: a line typed for the team goes to nobody as a guest's room opens again, in both looks")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    Host bob;
    bob.MakesGroups();
    REQUIRE(bob.Open(RoomAgainPort, "Bob", "Steel Rain"));
    MCTestGuest::JoinFromLan(RoomAgainPort, "Ann");
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t ann = manager.MyPlayerID;
    bob.SendNumbers(ann, {bob.Id(), ann});
    REQUIRE(SettleUntil([&] { return manager.ServerID == bob.Id() && manager.HasPlayerNumber && RoomScreenShown(); }));
    bob.SendSetup(ann);
    REQUIRE(SettleUntil([] { return MultiPlayer()->ClanGroupID != 0; }));
    const std::vector<MCLogChat::HistoryLine>& said = MultiPlayer()->Chat.Lines;
    const auto place = [&bob, ann]
    {
        bob.SendJoinTeam(ann, bob.Id(), MCRoomModel::Team2, 1);
        bob.SendJoinTeam(ann, ann, MCRoomModel::Team2, 0);
        REQUIRE(SettleUntil([ann] { return TeamOf(ann) == MCRoomModel::Team2; }));
    };

    place();
    InEachLook(
        [&]
        {
            const size_t lines = said.size();

            for (const bool toTeam : {true, false})
            {
                const MCTest::Scope reader(toTeam ? "to the team" : "to all");
                constexpr std::string_view Line = "Flank left";
                TypeInChat(Line, toTeam);
                bob.SendRoomAgain(ann);
                REQUIRE(SettleUntil([ann] { return TeamOf(ann) == MCRoomModel::NoTeam; }));
                Settle();
                CHECK_EQ(SayTyped(), std::string(toTeam ? std::string_view() : Line));
                CHECK(!TeamOn());

                // CLASSIC's room opens with no box given the keys (MCRoomScreen::FirstFocus): its box clicked again.
                if (Screen().Classic().has_value())
                {
                    Click(ChatKeys());
                }

                MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
                Settle();
                CHECK_EQ(said.size(), toTeam ? lines : lines + 1);
                place();
            }
        });
}

/// <summary>
/// Port fix (Redux HD): a launcher's guest is in the room a moment before the host's players' numbers come, and what it
/// says to everyone until then goes nowhere (MCSessionManager::SendMessageToGroup): Enter leaves the line in its box, and
/// says it once the numbers are there. Red before: it showed as said, and nobody got it.
/// </summary>
TEST_CASE_ISOLATED("game: a line entered before the room has numbered this game stays in its box, in both looks")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(UnnumberedAddress, true);
    const std::unique_ptr<Guest> guest = JoinRoom(UnnumberedAddress, GuestName);
    guest->Watch(MCMPMessageType::Chat);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    constexpr std::string_view Line = "Lasers only?";

    InEachLook(
        [&manager, Line]
        {
            const size_t lines = MultiPlayer()->Chat.Lines.size();
            TypeInChat(Line, false);
            LaunchedFromLobby = true;
            manager.HasPlayerNumber = false;
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            Settle();
            CHECK_EQ(SayTyped(), std::string(Line));
            CHECK_EQ(MultiPlayer()->Chat.Lines.size(), lines);
            manager.HasPlayerNumber = true;
            LaunchedFromLobby = false;
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            Settle();
            CHECK_EQ(SayTyped(), std::string());
            CHECK_EQ(MultiPlayer()->Chat.Lines.size(), lines + 1);
        });

    REQUIRE(SettleUntil([&guest] { return guest->ChatHeard().size() >= 2; }));
    CHECK_EQ(guest->ChatHeard(), (std::vector{std::string(Line), std::string(Line)}));
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE; the review of 12 Dec): what is half done in the room goes over F7 whole:
/// an RP figure typed on at its end whatever commas the other look puts in, a chat line longer than CLASSIC's box holds
/// (a narrower window's too) to its end, CLASSIC's MATCH OPTIONS tab in front again on the way back; MODERN's room with
/// its MATCH OPTIONS shut till CHANGE opens it.
/// </summary>
TEST_CASE_ISOLATED("game: an RP figure, a long chat line and MATCH OPTIONS' tab go over F7 as they stand")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(HandoverAddress, true);
    Screen().PressJoin(MultiPlayer()->SessionManager->MyPlayerID, MCRoomModel::Team1);
    Settle();

    // A digit typed in the other look goes on the end, past each comma MODERN's figure has and CLASSIC's hasn't.
    for (const bool classic : {true, false})
    {
        for (const auto& [typed, now] :
             {std::pair{"5000", 50001}, std::pair{"999", 9991}, std::pair{"999999", 9999991}})
        {
            const MCTest::Scope figure(std::format("{} typed in {}", typed, classic ? "CLASSIC" : "MODERN"));

            if (Screen().Classic().has_value() != classic)
            {
                SwitchStyle();
            }

            if (classic)
            {
                Click(Points(0));
                MCScreenInput::RealKey(SDL_SCANCODE_END);

                for (size_t digit = 0; digit < MostDigits; ++digit)
                {
                    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
                }
            }
            else
            {
                MCTestGuest::RealClickOn(Find("#points1"));
            }

            MCTestGuest::RealType(typed);
            Settle();
            SwitchStyle();
            MCTestGuest::RealType("1");
            Settle();
            CHECK_EQ(Room().Points(MCRoomModel::Team1), now);
        }
    }

    // The chat's line: 150 letters and more, its end the part that matters.
    constexpr int32_t Words = 18;
    constexpr std::string_view Ending = "WAIT FOR ME";
    std::string draft;

    for (int32_t word = 0; word < Words; ++word)
    {
        draft += std::format("word{:02}  ", word);
    }

    draft += Ending;

    if (Screen().Classic().has_value())
    {
        SwitchStyle();
    }

    SetWindow(Shapes[0].first, Shapes[0].second);
    MCTestGuest::RealClickOn(Find("#say"));
    MCTestGuest::RealType(draft);
    Settle();
    REQUIRE_EQ(SayTyped(), draft);
    SwitchStyle();
    CHECK_EQ(SayTyped(), draft);
    // Wide, then narrow again.
    SetWindow(Shapes[2].first, Shapes[2].second);
    SetWindow(Shapes[0].first, Shapes[0].second);
    CHECK_EQ(SayTyped(), draft);
    // CLASSIC's box takes no more than it holds, and gives up only what the player takes off.
    Click(ChatKeys());
    MCTestGuest::RealType("x");
    Settle();
    CHECK_EQ(SayTyped(), draft);
    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
    Settle();
    CHECK_EQ(SayTyped(), draft.substr(0, draft.size() - 1));
    MCTestGuest::RealType("E");
    Settle();
    SwitchStyle();
    CHECK_EQ(SayTyped(), draft.substr(0, draft.size() - 1));
    SwitchStyle();
    Click(ChatKeys());
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    Settle();
    CHECK(Said(draft.substr(draft.size() - Ending.size(), Ending.size() - 1)));
    CHECK_EQ(SayTyped(), std::string());

    // MATCH OPTIONS on WEAPONS, over to CLASSIC's tab and back.
    SwitchStyle();
    Screen().PressOptions();
    Settle();
    REQUIRE(MatchOptionsWindowShown());
    MatchOptionsWindow()->ShowTab(MCMatchOptionsWindow::MCTab::Weapons);
    Settle();
    SwitchStyle();
    CHECK(Classic().OptionsFront);
    // The weapon families' lines say what else each includes, whole at 4:3 (the user's, 13 Dec).
    CHECK_EQ(OptionLine("AUTOCANNONS"), std::string("INCLUDING ULTRAS AND LB-XS."));
    CHECK_EQ(OptionLine("GAUSS RIFLES"), std::string("INCLUDING LIGHT GAUSS AND RAIL GUN."));

    // Its rows made again for a change, not each frame.
    const uint64_t made = Classic().OptionsMade;
    Settle();
    CHECK_EQ(Classic().OptionsMade, made);
    REQUIRE(StepMatchOption(WeatherRow, 1));
    Settle();
    CHECK(Classic().OptionsMade > made);

    // MODERN's room comes up with MATCH OPTIONS shut, CHANGE opening it (the user's, 13 Dec: "the user should be able to
    // click the 'change' button"); back in CLASSIC, its tab still in front (red before: the window opened by itself).
    SwitchStyle();
    CHECK(!MatchOptionsWindowShown());
    MCTestGuest::RealClickOn(Find("#view-options"));
    Settle();
    REQUIRE(MatchOptionsWindowShown());
    MatchOptionsWindow()->Hide();
    Settle();
    SwitchStyle();
    CHECK(Classic().OptionsFront);
}

/// <summary>
/// Port-only (Redux HD): CLASSIC's room taken from MODERN with MATCH OPTIONS in front: MULTIPLAYER CHAT's tab is still, for
/// MODERN's room showed all that was said, or nothing was; a line said since blinks it. Red before: it blinked in a room
/// where nobody had said anything.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's chat tab blinks for a line said since F7, not for what MODERN showed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(ChatTabAddress, false);
    // Seen lit over more than its blink's whole second (MCRoomClassic's half seconds).
    const auto blinks = []
    {
        constexpr auto Watched = std::chrono::milliseconds(1200);
        const auto until = std::chrono::steady_clock::now() + Watched;
        bool lit = false;

        while (!lit && std::chrono::steady_clock::now() < until)
        {
            MCTestGuest::Step();
            lit = Classic().ChatBlink;
        }

        return lit;
    };

    const auto toClassic = []
    {
        Screen().PressOptions();
        Settle();
        REQUIRE(MatchOptionsWindowShown());
        SwitchStyle();
        REQUIRE(Classic().OptionsFront);
    };

    REQUIRE(MultiPlayer()->Chat.Lines.empty());
    toClassic();
    CHECK(!blinks());

    // Said in MODERN's room, which shows it.
    SwitchStyle();
    MultiPlayer()->Chat.AddLine("Ann is back.");
    Settle();
    toClassic();
    CHECK(!blinks());
    MultiPlayer()->Chat.AddLine("Bob is back.");
    CHECK(blinks());
}

/// <summary>
/// Port-only (CLASSIC): LOAD MAP, 0.7.3's window over CHOOSE MAP's model, at 4:3, 16:9 and 21:9: every map's there by its
/// file, the community's under their heading; picked by the mouse and the keys; switched with one picked, the same one
/// picked in both; a second click, and Enter, choose it, Escape doesn't.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's LOAD MAP lists, picks and loads every map by the mouse and the keys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(MapsAddress, true);
    // A map of the player's own whose file's name has a full stop in it: listed by its whole name.
    constexpr std::string_view Dotted = "ZZTRIAL1.1";
    const std::string dottedFile = GamePath(SavePath, Dotted, MCMatchMapExtension);
    REQUIRE(MCFileSystem::CopyFile(GamePath(SavePath, "CPTRBASE", MCMatchMapExtension), dottedFile));
    const std::unique_ptr<const std::string, void (*)(const std::string*)> takenAway(
        &dottedFile, [](const std::string* file) { CHECK(MCFileSystem::RemoveFile(*file)); });

    for (const auto& [width, height] : Shapes)
    {
        const MCTest::Scope shape(std::format("{}x{}", width, height));
        SetWindow(width, height);
        Click({Places::LoadMapLeft + Places::LoadMapWidth / 2, Places::LoadMapTop + 8, true});
        REQUIRE(ChooseMapWindowShown());
        MCChooseMapWindow& choose = *ChooseMapWindow();
        REQUIRE(
            SettleUntil([&choose, Dotted] { return std::ranges::contains(choose.Maps(), Dotted, &MCMatchMap::File); }));
        const auto seen = [&choose]
        {
            REQUIRE(choose.Classic().has_value());
            return choose.Classic()->get().Seen();
        };

        const uint64_t orders = choose.ClassicOrders();
        const std::vector<std::string> rows = seen().Rows;
        CHECK_EQ(std::ranges::count(rows, Dotted), 1);
        const auto heading = static_cast<int32_t>(std::ranges::find(rows, "COMMUNITY MAPS") - rows.begin());
        CHECK_EQ(rows.size(), choose.Maps().size() + (static_cast<size_t>(heading) < rows.size() ? 1 : 0));
        CHECK(std::ranges::is_sorted(rows.begin(), rows.begin() + heading));

        // The keys: from the top down, over the heading, to the end, the one picked always in view.
        MCScreenInput::RealKey(SDL_SCANCODE_HOME);
        Settle();
        CHECK_EQ(seen().Picked, 0);
        MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
        Settle();
        CHECK_EQ(seen().Picked, 1);
        MCScreenInput::RealKey(SDL_SCANCODE_END);
        Settle();
        CHECK_EQ(seen().Picked, static_cast<int32_t>(rows.size()) - 1);

        // What the box says of each, whole; the same in every window, so in the first alone.
        if (std::pair{width, height} == Shapes.front())
        {
            for (size_t at = 0; at < choose.Maps().size(); ++at)
            {
                choose.Pick(static_cast<int>(at));
                Settle();
                const auto [name, author, time] = PickSaid(choose.Document());
                CHECK(!name.empty());
                CHECK_EQ(author.empty(), choose.Maps()[at].By.empty());
                CHECK(!author.starts_with("By "));
                CHECK(!time.empty());
            }

            MCScreenInput::RealKey(SDL_SCANCODE_END);
            Settle();
        }

        // (The maps put in its order once, not for each one picked.)
        CHECK_EQ(choose.ClassicOrders(), orders);
        const int32_t most = seen().Offset;
        REQUIRE(most > 0);
        MCScreenInput::RealKey(SDL_SCANCODE_HOME);
        Settle();
        REQUIRE_EQ(seen().Offset, 0);

        // Scrolled every way, the one picked still picked.
        {
            constexpr int32_t ScrolledFrom = 5;
            const auto [rowX, rowY] = choose.Classic()->get().PointOf(ScrolledFrom);
            const auto [left, top] = OnChooser(rowX, rowY);
            MCClassicStage::CheckScrolls({left, top}, OnChooser(rowX, rowY + 1).second - top,
                                         [&seen] { return seen().Offset; });
            CHECK_EQ(seen().Picked, 0);

            // The list gone on by a key as a tap waits: the row under the finger is another, and the tap picks none.
            const MCScreenInput::MCTouchScreen touchScreen;
            MCScreenInput::PixelFinger(SDL_EVENT_FINGER_DOWN, left, top, Frame);
            MCScreenInput::RealKey(SDL_SCANCODE_END);
            const int32_t last = seen().Picked;
            CHECK(last > 0);
            MCScreenInput::PixelFinger(SDL_EVENT_FINGER_UP, left, top, Frame);
            CHECK_EQ(seen().Picked, last);
            // A tap on a list left alone picks its row.
            MCScreenInput::RealKey(SDL_SCANCODE_HOME);
            Settle();
            MCScreenInput::PixelFinger(SDL_EVENT_FINGER_DOWN, left, top, Frame);
            MCScreenInput::PixelFinger(SDL_EVENT_FINGER_UP, left, top, Frame);
            CHECK_EQ(seen().Picked, ScrolledFrom);
            MCScreenInput::RealKey(SDL_SCANCODE_HOME);
            Settle();
        }

        // The slider dragged a little moves the list a little, whatever the window's scale.
        constexpr int32_t Little = 4;
        constexpr int32_t LeastShare = 4;
        constexpr int32_t OnSlider = MCClassicTokens::Scroll::ArrowHeight + 5;
        DragPixels(OnListBar(choose.Classic()->get(), OnSlider), OnListBar(choose.Classic()->get(), OnSlider + Little));
        CHECK(seen().Offset > 0);
        CHECK(seen().Offset < most / LeastShare);
        MCScreenInput::RealKey(SDL_SCANCODE_HOME);
        Settle();

        // An arrow held as the menus switch is let go with them.
        const auto [arrowX, arrowY] = OnListBar(choose.Classic()->get(), MCClassicTokens::Chooser::PaneHeight - 5);
        MCScreenInput::PixelMove(arrowX, arrowY, Frame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, arrowX, arrowY, Frame);
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        MCScreenInput::PixelMove(0.0f, 0.0f, Frame);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, 0.0f, 0.0f, Frame);
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        const int32_t held = seen().Offset;
        SDL_Delay(static_cast<uint32_t>(2 * MCClassicTokens::Scroll::RepeatMs));
        Settle();
        CHECK_EQ(seen().Offset, held);
        MCScreenInput::RealKey(SDL_SCANCODE_HOME);
        Settle();

        // The mouse: the third row, then the window switched away and back on it.
        constexpr int32_t Third = 2;
        ClickRow(choose.Classic()->get(), Third);
        Settle();
        CHECK_EQ(seen().Picked, Third);
        CHECK(!seen().Boxes[2].empty());
        const std::string picked = choose.Maps()[static_cast<size_t>(choose.Picked())].File;
        // Scrolled on past it: there after the switches too.
        MCScreenInput::RealWheel(-Third);
        Settle();
        const int32_t scrolled = seen().Offset;
        CHECK(scrolled > 0);
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        REQUIRE(ChooseMapWindowShown());
        CHECK(!choose.Classic().has_value());
        CHECK_EQ(choose.Maps()[static_cast<size_t>(choose.Picked())].File, picked);
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK_EQ(seen().Picked, Third);
        CHECK_EQ(seen().Offset, scrolled);

        // Another picked in CLASSIC, far down: MODERN's list shows it, though it was left at its top.
        MCScreenInput::RealKey(SDL_SCANCODE_END);
        Settle();
        const int32_t last = seen().Picked;
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        REQUIRE(!choose.Classic().has_value());
        CHECK(PickedInView(choose));
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK_EQ(seen().Picked, last);
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Settle();
        CHECK(!ChooseMapWindowShown());
        Click({Places::LoadMapLeft + Places::LoadMapWidth / 2, Places::LoadMapTop + 8, true});
        MCScreenInput::RealKey(SDL_SCANCODE_HOME);
        Settle();
        ClickRow(choose.Classic()->get(), Third);
        ClickRow(choose.Classic()->get(), Third);
        Settle();
        CHECK(!ChooseMapWindowShown());
        CHECK_EQ(Room().LoadedMission, std::filesystem::path(picked).stem().string());
    }
}

/// <summary>
/// Port-only (CLASSIC): what 0.7.3 never had, in its room: CHOOSE CAMPAIGN for a room of three, MCO's players waiting in
/// the PLAYER LIST with REMOVE, LET IN in BEGIN PLANNING's place.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's room offers CHOOSE CAMPAIGN, and lists MCO's waiting players with LET IN")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    // No co-op campaign an earlier test kept, which would stand above New campaign.
    std::optional<MCTestGame::PinnedSaves> saves;
    HostRoom(CampaignAddress, true, CampaignPlayers, [&saves] { saves.emplace(); });
    ShootAtEachShape("2 choose campaign");
    REQUIRE(Find("#choose-campaign").IsVisible(true));
    SetWindow(Windows[2].first, Windows[2].second);
    constexpr int32_t ChooseTop = 227;
    Click({Places::LoadMapLeft + Places::LoadMapWidth / 2, ChooseTop, true});
    REQUIRE(ChooseCampaignWindowShown());

    // 0.7.3's LOAD MAP's look: each campaign, the picked one open with a new one under it; down and up go through every
    // row they can pick, and a switch to MODERN and back keeps the pick.
    MCChooseCampaignWindow& choose = *ChooseCampaignWindow();

    for (const auto& [width, height] : Shapes)
    {
        const MCTest::Scope shape(std::format("{}x{}", width, height));
        SetWindow(width, height);
        const auto seen = [&choose]
        {
            REQUIRE(choose.Classic().has_value());
            return choose.Classic()->get().Seen();
        };

        MCScreenInput::RealKey(SDL_SCANCODE_HOME);
        Settle();
        const size_t campaigns = choose.Model().Campaigns().size();
        CHECK_EQ(seen().Rows.size(), campaigns + choose.Model().Rows().size());
        CHECK_EQ(seen().Picked, 1);
        CHECK_EQ(choose.Model().PickedCampaign(), 0);

        for (size_t at = 1; at < campaigns; ++at)
        {
            MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
            Settle();
            CHECK_EQ(choose.Model().PickedCampaign(), static_cast<int32_t>(at));
            CHECK(choose.Model().Choice().has_value());
        }

        MCScreenInput::RealKey(SDL_SCANCODE_UP);
        Settle();
        CHECK_EQ(choose.Model().PickedCampaign(), static_cast<int32_t>(campaigns) - 2);
        ClickRow(choose.Classic()->get(), 0);
        Settle();
        CHECK_EQ(choose.Model().PickedCampaign(), 0);
        MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
        Settle();
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK(!choose.Classic().has_value());
        CHECK_EQ(choose.Model().PickedCampaign(), 1);
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        Settle();
        CHECK_EQ(seen().Picked, 2);
        CHECK_EQ(seen().Boxes[0], std::string("1"));
        CHECK_EQ(seen().Boxes[1], std::string("1"));
        const auto [title, authors, saved] = PickSaid(choose.Document());
        CHECK_EQ(title, choose.Model().Title());
        CHECK_EQ(authors, choose.Model().Authors());
        CHECK(saved.empty());
    }

    ShootAtEachShape("12 load campaign");
    SetWindow(Windows[2].first, Windows[2].second);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    CHECK(!ChooseCampaignWindowShown());

    MCMcoSeats::SetWaitingForTests(
        std::vector{MCMcoSeats::MCWaiting{.Name = "Clanner", .Ready = true, .ClientId = "seat-1"}});
    Settle();
    CHECK(Find(".name.waiting").IsVisible(true));
    CHECK(Find("#let-in").IsVisible(true));
    CHECK(!Find("#begin").IsVisible(true));
    ShootAtEachShape("3 waiting on mco");
    SetWindow(Windows[0].first, Windows[0].second);
    Click(PoolName(1), SDL_BUTTON_RIGHT);
    CHECK_EQ(RemoveAsked(), std::string("Remove Clanner from the game? They can't come back for 10 minutes."));
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCMcoSeats::SetWaitingForTests({});
    Settle();
}

/// <summary>
/// Port-only (the user's, 13 Dec: "Yes check classic screens"): CLASSIC's room with the longest names in it, its host's,
/// a guest's, a player waiting on MCO's and the game's, at each of the players' windows: every word whole in its box,
/// nothing past the window or over words but as 1998 drew it (MCTestGame::ClassicProblems). A campaign's name isn't
/// one: CHOOSE CAMPAIGN lists the release's two.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's room keeps the longest names whole and clear at the players' windows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(LongNamesAddress, true, Players, {}, LongestPlayer, LongestGame);
    const std::unique_ptr<Guest> guest = JoinRoom(LongNamesAddress, LongestGuest);
    MCMcoSeats::SetWaitingForTests(
        std::vector{MCMcoSeats::MCWaiting{.Name = std::string(LongestPlayer), .Ready = true, .ClientId = "seat-1"}});

    for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
    {
        SetWindow(window.Width, window.Height);
        const std::string where = std::format("{}x{}: ", window.Width, window.Height);
        CHECK_EQ(where + MCTestGame::ClassicProblems(MCRmlFlow::Menus().Menus().Context()), where);
    }

    MCMcoSeats::SetWaitingForTests({});
    Settle();
}

/// <summary>
/// Port-only (the user's, 28 Dec: "when i pick and drag a name in the classic session lobby, the player name is smaller"):
/// a name dragged off CLASSIC's PLAYER LIST and off a team is as large as where it was picked, and as far from the
/// pointer, at every window: its letters' pixels are found again the drag's length away. RmlUi's copy hangs from the
/// pointer, outside the stage, and was drawn in the stage's own pixels.
/// </summary>
TEST_CASE_ISOLATED("game: a name dragged in CLASSIC's room keeps its size under the pointer")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // A letter's pixels, over the bar's and the well's; found again within half of one of 1998's: off the stage they
    // aren't laid whole on the window's.
    constexpr int Bright = 170;
    constexpr double MostLost = 0.05;
    constexpr double MostUneven = 0.2;
    constexpr int32_t EmptyRow = 3;
    const MCTestGame::KeepPrefs kept;
    HostRoom(CarriedAddress, true);
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;

    const auto lit = [](const MCDisplay::MCShownScreen& shown, int x, int y)
    {
        if (x < 0 || y < 0 || x >= shown.Width || y >= shown.Height)
        {
            return false;
        }

        const SDL_Color pixel =
            shown.Pixels[static_cast<size_t>(y) * static_cast<size_t>(shown.Width) + static_cast<size_t>(x)];
        return std::min({pixel.r, pixel.g, pixel.b}) >= Bright;
    };

    // Picked at one spot, carried to an empty row of the PLAYER LIST, its words looked for, and put back.
    const auto carry = [&](std::string_view list, MCSpot name, int32_t textLeft, int32_t textTop)
    {
        MCDisplay& display = *MCInput::Display();
        const std::pair from = At(name.X, name.Y, name.Right);
        const MCSpot empty = PoolName(EmptyRow);
        const std::pair over = At(empty.X, empty.Y, empty.Right);
        // Whole pixels along, so the letters fall on the window's pixels alike.
        const std::pair to{from.first + std::round(over.first - from.first),
                           from.second + std::round(over.second - from.second)};
        MCScreenInput::PixelMove(from.first, from.second, Frame);
        Settle();
        const auto before = display.ReadWindow();
        REQUIRE(before.has_value());
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, from.first, from.second, Frame);
        // RmlUi hangs the copy from where the first move ends: a hand's is a pixel.
        const float picked = from.first + 1.0f;
        MCScreenInput::PixelMove(picked, from.second, Frame);

        for (int32_t step = 1; step <= DragFrames; ++step)
        {
            const float share = static_cast<float>(step) / DragFrames;
            MCScreenInput::PixelMove(std::lerp(picked, to.first, share), std::lerp(from.second, to.second, share),
                                     Frame);
        }

        const auto during = display.ReadWindow();
        REQUIRE(during.has_value());
        const auto [left, top] = At(textLeft, textTop, name.Right);
        const auto [right, bottom] = At(textLeft + Places::PlayerNameWidth - Places::PlayerTextLeft,
                                        textTop + Places::PlayerNameHeight - Places::PlayerTextTop, name.Right);
        const auto alongX = static_cast<int>(to.first - picked);
        const auto alongY = static_cast<int>(to.second - from.second);
        const int reach = std::max(static_cast<int>(std::lround(StepDown(name, 1) / 2.0f)), 1);
        int letters = 0;
        int carried = 0;
        int lost = 0;

        for (int y = static_cast<int>(top); y < static_cast<int>(bottom); ++y)
        {
            for (int x = static_cast<int>(left); x < static_cast<int>(right); ++x)
            {
                carried += lit(*during, x + alongX, y + alongY) ? 1 : 0;

                if (!lit(*before, x, y))
                {
                    continue;
                }

                ++letters;
                bool found = false;

                for (int nearY = -reach; nearY <= reach && !found; ++nearY)
                {
                    for (int nearX = -reach; nearX <= reach && !found; ++nearX)
                    {
                        found = lit(*during, x + alongX + nearX, y + alongY + nearY);
                    }
                }

                lost += found ? 0 : 1;
            }
        }

        const MCTest::Scope found(std::format("{} letter pixels, {} carried, {} lost", letters, carried, lost));
        CHECK(letters > 0);
        CHECK(lost <= letters * MostLost);
        CHECK(std::abs(carried - letters) <= letters * MostUneven);

        if (const std::optional<std::filesystem::path> shot =
                MCMenusPictures::ShotPath(std::format("carried off {} {}x{}", list, during->Width, during->Height));
            shot.has_value())
        {
            CHECK(MCTestGame::SaveWholeWindow(*shot));
        }

        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, to.first, to.second, Frame);
        Settle();
    };

    constexpr std::pair TallMac{3600, 2260};

    for (const auto& [width, height] : {Windows[0], Windows[1], Windows[2], Windows[3], Windows[4], TallMac})
    {
        const MCTest::Scope window(std::format("{}x{}", width, height));
        SetWindow(width, height);
        carry("the list", PoolName(0), Places::PoolNameLeft + Places::PlayerTextLeft,
              Places::PoolNameTop + Places::PlayerTextTop);
        Screen().Drop(host, MCRoomModel::Team1, 0);
        Settle();
        // From a team back onto the list, which takes them off it.
        const MCSpot place = TeamPlace(0, 0);
        carry("a team", place, Places::TeamPlaceLeft[0] + Places::TeamNameInset + Places::PlayerTextLeft,
              Places::TeamPlaceTop + Places::TeamNameInset + Places::PlayerTextTop);
        Screen().Drop(host, MCRoomModel::NoTeam, 0);
        Settle();
    }
}

/// <summary>
/// Port-only (CLASSIC; the workspace's SPEC-coop.md, "Joining"): a co-op campaign's room in 0.7.3's: SEATS over the
/// teams' place and the players not in a seat in the PLAYER LIST, from the model the remade room's are; the host's
/// buttons on both seat and move them, at every window size.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's co-op room seats and moves its players by the host's buttons at every window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    AttachArt();
    const std::string copy = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, CoopSeats, CoopMission);
    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(CoopPort, CoopSeats[0], "Saturday campaign", CampaignPlayers);
    REQUIRE(SettleUntil(MCTestGuest::InRoom));
    REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), copy));
    const auto join = [](std::string_view name, size_t key)
    {
        std::unique_ptr<Guest> guest = JoinRoom(CoopPort, name);
        guest->AskSeat(MultiPlayer()->SessionManager->MyPlayerID, MCTestGuest::CoopSecretFor(key));
        REQUIRE(SettleUntil([&guest] { return MCCoopSession::Current()->get().Asked(guest->Id()); }));
        Settle();
        return guest;
    };

    const std::unique_ptr<Guest> ironside = join(CoopSeats[IronsideSeat], IronsideSeat);
    const std::unique_ptr<Guest> talon = join("Talon", NewcomerKey);
    const MCCoopRoomView::MCSeen seen = Screen().Coop().Seen();
    REQUIRE(seen.Shown);
    REQUIRE_EQ(seen.Seats.size(), CoopSeats.size());
    REQUIRE_EQ(seen.Waiting.size(), size_t{1});
    CHECK(Find("#seats").IsVisible(true));
    ShootAtEachShape("4 co-op host");

    // Fox and Ironside change seats by the first seat's button (its right one SEAT 3 when that's open too), and back.
    const auto seatOf = [](uint32_t player) { return MCCoopSession::Current()->get().Campaign.SeatOf(player); };

    for (const auto& [width, height] : Windows)
    {
        const MCTest::Scope window(std::format("{}x{}", width, height));
        SetWindow(width, height);
        // Ironside's row's leftmost button (SEAT 1 of 1 and 3), in from the panel's right edge.
        constexpr int32_t ButtonIn = 80;
        constexpr int32_t RowMiddle = 20;
        const MCSpot button{Places::SeatsLeft + Places::SeatsWidth - ButtonIn,
                            Places::SeatsTop + Places::SeatsHead + Places::SeatsRow + RowMiddle, true};
        Click(button);
        CHECK_EQ(seatOf(ironside->Id()), std::optional(size_t{0}));
        Click(button);
        CHECK_EQ(seatOf(ironside->Id()), std::optional(IronsideSeat));
    }

    // Talon into Kestrel's, by the button on the PLAYER LIST that names her: asked first, cancelled, then agreed to.
    const std::string replace = ".wait-seats .button";
    const std::vector<std::string> buttons = Screen().Coop().Seen().Buttons;
    CHECK(std::ranges::contains(buttons, "Talon: Replace Kestrel"));

    for (const auto& [width, height] : Windows)
    {
        const MCTest::Scope window(std::format("{}x{}", width, height));
        SetWindow(width, height);
        Rml::ElementList shown;
        Screen().Document()->get().QuerySelectorAll(shown, replace);
        const auto button = std::ranges::find_if(shown, [](Rml::Element* each) { return each->IsVisible(true); });
        REQUIRE(button != shown.end());
        // Its middle on the stage (RmlUi's boxes are in the stage's pixels, before its scale).
        const auto [x, y] = MiddleOf(**button);
        Click({static_cast<int32_t>(x), static_cast<int32_t>(y), false});
        REQUIRE(MCRmlDialogs::Shown());
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Heading, std::string("Replace Kestrel with Talon?"));

        if (std::pair{width, height} == Windows.back())
        {
            MCRmlDialogs::Dialog()->PressMain();
        }
        else
        {
            MCRmlDialogs::Dialog()->PressOther();
        }

        Settle();
        CHECK(!MCRmlDialogs::Shown());
    }

    CHECK_EQ(seatOf(talon->Id()), std::optional(CoopSeats.size() - 1));
    ShootAtEachShape("5 co-op seated");

    // CHANGE: LOAD CAMPAIGN over it, on the campaign it plays, its players and when it was saved.
    ShowChooseCampaignWindow(MCCoopChoice{.Campaign = MCSaves::MCCampaign::Original, .Kept = copy},
                             [](const MCCoopChoice&) {});
    Settle();
    REQUIRE(ChooseCampaignWindowShown());
    CHECK_EQ(ChooseCampaignWindow()->Model().PickedRow(), 0);
    CHECK_EQ(ChooseCampaignWindow()->Classic()->get().Seen().Rows[1], std::string("Fox, Ironside, Talon"));
    CHECK(!PickSaid(ChooseCampaignWindow()->Document())[2].empty());
    ShootAtEachShape("14 load campaign, a saved one");
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    Click(OptionsTab());
    ShootAtEachShape("6 co-op options");
    // The campaign's one option, its DIFFICULTY: the host's, said as what it does (the user's, 13 Dec).
    CHECK_EQ(Find("#options .option .second").GetInnerRML(), std::string("APPLIES TO EVERY PLAYER."));

    // Port-only (the 0.8.6 trial's playtest: "for coop difficulty, can you make it adjustable"): the host's press steps
    // it on as a match option's does, the right button back: Preferences' own setting, told to every game.
    const auto shownDifficulty = [] { return Find("#options .option .setting .text").GetInnerRML(); };
    const int32_t was = GameDifficulty;
    const int32_t next = (was + 1) % MCCoopDifficulties;
    REQUIRE_EQ(shownDifficulty(), std::string(ClassicDifficulties[static_cast<size_t>(was)]));
    ironside->Watch(MCMPMessageType::CoopSeats);
    Click(OptionRow(0));
    Settle();
    CHECK_EQ(GameDifficulty, next);
    CHECK_EQ(MCCoopSession::PlayedDifficulty(), std::optional(next));
    CHECK_EQ(shownDifficulty(), std::string(ClassicDifficulties[static_cast<size_t>(next)]));
    REQUIRE(SettleUntil([&ironside] { return !ironside->Watched(MCMPMessageType::CoopSeats).empty(); }));
    const std::optional<MCCoopSeatTable> told = MCReadCoopSeats(ironside->Watched(MCMPMessageType::CoopSeats).back());
    REQUIRE(told.has_value());
    CHECK_EQ(told->Difficulty, next);
    Click(OptionRow(0), SDL_BUTTON_RIGHT);
    Settle();
    CHECK_EQ(GameDifficulty, was);
    CHECK_EQ(shownDifficulty(), std::string(ClassicDifficulties[static_cast<size_t>(was)]));

    // F7 from the campaign's DIFFICULTY: MODERN's room, which shows it, not a match's options, none of which the host can
    // change here; back on the same tab.
    REQUIRE(Classic().OptionsFront);
    const std::optional<uint32_t> rules = MultiPlayer()->Played.Rules;
    MCScreenInput::RealKey(SDL_SCANCODE_F7);
    Settle();
    REQUIRE(!Screen().Classic().has_value());
    CHECK(!MatchOptionsWindowShown());
    Screen().PressOptions();
    Settle();
    CHECK(!MatchOptionsWindowShown());
    CHECK(!StepMatchOption(WeatherRow, 1));
    CHECK(!MultiPlayer()->Played.Weather.has_value());
    CHECK(MultiPlayer()->Played.Rules == rules);

    if (MatchOptionsWindowShown())
    {
        MatchOptionsWindow()->Hide();
    }

    MCScreenInput::RealKey(SDL_SCANCODE_F7);
    Settle();
    CHECK(Classic().OptionsFront);

    // A match's map in the room, the session still holding a campaign (the host's own CHOOSE lets go of its: here the map
    // alone is loaded): the match's options are the host's.
    GlobalLog()->Room.LoadMission("ARENA");
    Settle();
    REQUIRE(MCCoopSession::Current().has_value());
    REQUIRE(!Screen().Coop().Seen().Shown);
    CHECK(CanSetMatchOption(WeatherRow));

    // (These guests' files aren't the game's: the room says so first.)
    if (MCRmlDialogs::Shown())
    {
        MCRmlDialogs::Dialog()->PressMain();
        Settle();
    }

    // F7 from that tab: MODERN's room, MATCH OPTIONS shut till CHANGE opens it.
    MCScreenInput::RealKey(SDL_SCANCODE_F7);
    Settle();
    CHECK(!MatchOptionsWindowShown());
    MCTestGuest::RealClickOn(Find("#view-options"));
    Settle();
    CHECK(MatchOptionsWindowShown());
}

/// <summary>--classic-room-shots &lt;folder&gt;: a match's CLASSIC room, its MATCH OPTIONS and its REMATCH.</summary>
TEST_CASE_ISOLATED("tool: --classic-room-shots shoots CLASSIC's room at 4:3, 16:9 and 21:9")
{
    if (!ShotsFolder().has_value() || !MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    HostRoom(ShotsAddress, true);
    // Guests of a build that rejoins a rematch itself: the room keeps their places meanwhile.
    constexpr uint32_t BeforeRematchAll = MCMatchFeature::Supported & ~MCMatchFeature::RematchAll;
    const std::unique_ptr<Guest> ann = JoinRoom(ShotsAddress, "Ann", BeforeRematchAll);
    const std::unique_ptr<Guest> bob = JoinRoom(ShotsAddress, "Bob", BeforeRematchAll);
    Screen().PressJoin(MultiPlayer()->SessionManager->MyPlayerID, MCRoomModel::Team1);
    Screen().PressJoin(ann->Id(), MCRoomModel::Team2);
    // Six players' lights (before a map of fewer), and the mouse over the bar's switch.
    std::vector<std::unique_ptr<Guest>> more;

    for (const std::string_view name : {"Cat", "Dan", "Eve"})
    {
        more.push_back(JoinRoom(ShotsAddress, name));
    }

    ShootAtEachShape("15 six players, the switch's help", true);
    more.clear();
    Settle();

    constexpr std::string_view ShotMission = "ARENA";
    const uint32_t held = MCMissionDataHash(GamePath(SavePath, ShotMission, ".mpk"));
    ann->AnswerFiles(held);
    bob->AnswerFiles(held);
    Room().ChooseMission(std::string(ShotMission));
    Settle();
    MCRoomScreen::Say("Ready when you are.", false);
    Settle();
    ShootAtEachShape("1 match host");

    SetWindow(Windows[1].first, Windows[1].second);
    Click({Places::LoadMapLeft + Places::LoadMapWidth / 2, Places::LoadMapTop + 8, true});
    REQUIRE(ChooseMapWindowShown());
    ShootAtEachShape("11 load map");
    // The community map with the longest credit, where the copy has any.
    const std::vector<MCMatchMap>& maps = ChooseMapWindow()->Maps();
    ChooseMapWindow()->Pick(static_cast<int>(
        std::ranges::max_element(maps, {}, [](const MCMatchMap& map) { return map.By.size(); }) - maps.begin()));
    Settle();
    ShootAtEachShape("11b load map, a community one");
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    SwitchStyle();
    ShootAtEachShape("13 modern room");
    SwitchStyle();
    Click(OptionsTab());
    ShootAtEachShape("7 match options");
    Click(ChatTab());

    // The match over, the host's REMATCH: its room again, the guests' places kept.
    const std::shared_ptr<MCFidpSession> firstRoom = MultiPlayer()->SessionManager->CurrentSession();
    MCRoomEnd::MatchStarts();
    MCRoomEnd::Rematch();
    REQUIRE(SettleUntil([&] { return !ann->RoomEnds().empty() && !bob->RoomEnds().empty(); }));
    ann->Leave();
    bob->Leave();
    REQUIRE(SettleUntil([&firstRoom]
                        { return RoomScreenShown() && MultiPlayer()->SessionManager->CurrentSession() != firstRoom; }));
    AttachArt();
    Settle();
    ShootAtEachShape("8 rematch host");
}

/// <summary>Port-only (CLASSIC): a guest's room, its host's map and teams set, with --classic-room-shots.</summary>
TEST_CASE_ISOLATED("tool: --classic-room-shots shoots a guest's CLASSIC room at 4:3, 16:9 and 21:9")
{
    if (!ShotsFolder().has_value() || !MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    AttachArt();
    MCTestGuest::OpenLan();
    Host bob;
    REQUIRE(bob.Open(GuestShotsPort, "Bob", "Steel Rain"));
    MCTestGuest::JoinFromLan(GuestShotsPort, "Ann");
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    bob.SendNumbers(ann, {bob.Id(), ann});
    REQUIRE(SettleUntil([&bob] { return MultiPlayer()->SessionManager->ServerID == bob.Id() && RoomScreenShown(); }));
    bob.SendLoadMission(ann, GamePath(SavePath, "ARENA", ".mpk"));
    bob.SendJoinTeam(ann, bob.Id(), MCRoomModel::Team1, 0);
    bob.SendJoinTeam(ann, ann, MCRoomModel::Team2, 0);
    REQUIRE(SettleUntil([ann] { return Room().LoadedMission == "ARENA" && Room().Team2Players[0] == ann; }));
    MultiPlayer()->Chat.ProcessChatString(bob.Id(), "Evening all.", ChatToAll);
    Settle();
    ShootAtEachShape("9 match guest");
    Click(OptionsTab());
    ShootAtEachShape("10 match options guest");
}

namespace
{
    /// <summary>BRIEFING's "%s has entered the mission." and the buffer it is cut to (MCDeploy's ReadyString).</summary>
    constexpr uint32_t EnteredString = 0x379;
    constexpr int EnteredLength = 199;
    /// <summary>A chat history wide enough for each of the notices test's lines on one row.</summary>
    constexpr int32_t WideHistory = 600;

    /// <summary>The rows CLASSIC's chat history draws <paramref name="chat"/> in (each its runs' words), top first.</summary>
    std::vector<std::string> ClassicRows(const MCLogChat& chat)
    {
        std::map<int32_t, std::vector<std::pair<int32_t, std::string>>> rows;

        for (const MCClassicMatch::MCHistoryRun& piece : MCClassicMatch::HistoryRuns(chat, WideHistory, 0))
        {
            rows[piece.Run.Y].emplace_back(piece.Run.X, piece.Run.Text);
        }

        std::vector<std::string> shown;

        for (auto& [y, runs] : rows)
        {
            std::ranges::sort(runs);
            std::string row;

            for (const auto& [x, text] : runs)
            {
                row += text;
            }

            shown.push_back(row);
        }

        return shown;
    }
}

/// <summary>
/// Port-only (the 0.8.6 trial's playtest: "error in these system strings"): the game's notices a game sends as its
/// player's line show in CLASSIC's chat as the game's own lines do, as MODERN's chat shows them: "Guest has left the
/// game.", the new server's "Commander is now the server." with its name the sentence's subject, BRIEFING's "%s has
/// entered the mission." (1998's, unmarked: by its text), none with its sayer's name in front; a player's own line keeps
/// it. The match's chat box takes them so too (red before: "Commander: is now the server.").
/// </summary>
/// <summary>
/// Port fix (the user's 21 Dec): a player's line in CLASSIC's chat history and the battle's chat box names its sayer with
/// the name's ™ (the 1998 fonts' 0x99) and a '%' (the formatter's "%%", drawn as one), as the room shows the name: the
/// typed line's bytes left both out ("Commander:" for "Commander%™:"). The room's foot names MCO's waiting player with
/// its ™ too, an accented letter in capitals (it showed the ™'s three UTF-8 bytes: "ACEâ„¢ IS WAITING IN MECHCOMMANDER
/// ONLINE.", and "é" as it was).
/// </summary>
TEST_CASE_ISOLATED(
    "game: a name's trade mark sign shows in CLASSIC's room: a sayer's in the chat, MCO's waiting player's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(SayerNameAddress, true);
    MCLogChat& chat = MultiPlayer()->Chat;
    const uint32_t me = MultiPlayer()->SessionManager->MyPlayerID;
    const std::shared_ptr<MCFidpPlayer> player = MultiPlayer()->SessionManager->MyPlayer();
    REQUIRE(player != nullptr);
    // The name's ™ as UTF-8, and as the game fonts list it; kept out of std::format's format strings (not UTF-8).
    player->Name = std::string(HostName) + "%\xe2\x84\xa2";
    chat.ProcessChatString(me, std::string(ChatLine), ChatToAll, MCChatKind::Said);
    Settle();

    const std::vector<std::string> rows = ClassicRows(chat);
    REQUIRE(!rows.empty());
    CHECK(rows.back().starts_with(std::string(HostName) + "%\x99:"));
    CHECK(rows.back().ends_with(ChatLine));

    const std::string battleLine = MCLogChat::PlayerLine(me, ChatLine, ChatToAll).Text;
    CHECK(battleLine.find(std::string(HostName) + "%%\x99: ") != std::string::npos);

    MCMcoSeats::SetWaitingForTests(std::vector{MCMcoSeats::MCWaiting{.Name = "Ac\xc3\xa9\xe2\x84\xa2", .Ready = true}});
    Settle();
    const std::vector<std::string> foot = Classic().Waits;
    MCMcoSeats::SetWaitingForTests(std::nullopt);
    REQUIRE(!foot.empty());
    CHECK(foot.front().starts_with("AC\xc3\x89\xe2\x84\xa2 IS WAITING"));
}

TEST_CASE_ISOLATED("game: CLASSIC's chat shows the game's notices as the game's, no sayer's name in front")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(NoticesAddress, true);
    MCLogChat& chat = MultiPlayer()->Chat;
    const uint32_t me = MultiPlayer()->SessionManager->MyPlayerID;
    const std::string entered =
        MCFormatPrintf(LoadGameString(EnteredString, EnteredLength).c_str(), std::string(HostName).c_str());
    chat.ProcessChatString(me, "Guest has left the game.", ChatToAll, MCChatKind::Notice);
    chat.ProcessChatString(me, "is now the server.", ChatToAll, MCChatKind::Notice);
    chat.ProcessChatString(me, entered, ChatToAll);
    chat.ProcessChatString(me, std::string(ChatLine), ChatToAll, MCChatKind::Said);
    Settle();

    const std::vector<std::string> rows = ClassicRows(chat);
    REQUIRE(rows.size() >= 4);
    const std::vector<std::string> last(rows.end() - 4, rows.end());
    CHECK_EQ(last[0], std::string("Guest has left the game."));
    CHECK_EQ(last[1], std::format("{} is now the server.", HostName));
    CHECK_EQ(last[2], entered);
    CHECK(last[3].starts_with(std::format("{}:", HostName)));
    CHECK(last[3].ends_with(ChatLine));

    // Port fix (Redux HD): a sayer the room hasn't numbered yet: their name grey, as MODERN shows it, never the black
    // letters it was in, on black.
    MCLogChat unnumbered;
    unnumbered.AddLine("%fc0Bob: %fc6Which team?");
    const std::vector<MCClassicMatch::MCHistoryRun> runs = MCClassicMatch::HistoryRuns(unnumbered, WideHistory, 0);
    REQUIRE(!runs.empty());
    CHECK(std::ranges::any_of(runs, [](const auto& piece) { return piece.Run.Font == GreyFont; }));
    CHECK(std::ranges::none_of(runs, [](const auto& piece) { return piece.Run.Font == BlackFont; }));

    // The match's chat box: the line as the battle has it, the game's own notice line.
    const std::string battleLine = MCLogChat::PlayerLine(me, "is now the server.", ChatToAll).Text;
    CHECK_EQ(MCChatView::NoticeBytes(battleLine, std::string(HostName), MCChatKind::Notice),
             std::optional(std::format("{} is now the server.", HostName)));
    CHECK(!MCChatView::NoticeBytes(MCLogChat::PlayerLine(me, ChatLine, ChatToAll).Text, std::string(HostName),
                                   MCChatKind::Said)
               .has_value());
}

/// <summary>
/// Port fix (Redux HD): what another player's game sends as their line is what they could have typed: at most its 255
/// characters, no control characters, and a '%' only itself, never the chat formatter's code, so it's one line in one
/// colour, and the same in both looks, MODERN's screen taking no markup from it. An ordinary line (an accent, an emoji's
/// words), and a game's notice with a '%' in its name, are as they were.
/// Red before: CLASSIC took the codes (the colour, a second line that looked another player's), MODERN left the colour's
/// out and showed the rest, and both showed as much as was sent; a notice's '%' was two in MODERN.
/// </summary>
TEST_CASE_ISOLATED("game: a line another player's game sends reads as typed text, the same in both looks")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(PlainSpeechAddress, true);
    const std::unique_ptr<Guest> guest = JoinRoom(PlainSpeechAddress, GuestName);
    const uint32_t me = MultiPlayer()->SessionManager->MyPlayerID;
    MCLogChat& chat = MultiPlayer()->Chat;
    constexpr size_t Most = MCLogChat::MaxLength;
    // (About as long as a message goes: MCDirectPlay drops one past 0x200 bytes.)
    constexpr size_t TooLong = 450;
    const std::string longest(Most, 'x');
    // A code at every other character, cut between a '%' and its letter.
    std::string codes;

    while (codes.size() < TooLong)
    {
        codes += "%n";
    }

    // Each control character with a letter after it.
    std::string controls;
    constexpr char LastControl = 0x1f;

    for (char control = 1; control <= LastControl; ++control)
    {
        controls += {control, 'a'};
    }

    // What's sent, and what each look shows after its sayer's name.
    struct MCSent
    {
        std::string Text;
        std::string Shown;
    };

    const std::array<MCSent, 10> lines = {{
        {.Text = "Hold the ridge, 5 to 1", .Shown = "Hold the ridge, 5 to 1"},
        {.Text = "%fc2Red alert", .Shown = "%fc2Red alert"},
        {.Text = "Hi%nCommander: %fc6I give up", .Shown = "Hi%nCommander: %fc6I give up"},
        {.Text = "One\ttwo\nthree\x7f\x01", .Shown = "Onetwothree"},
        {.Text = "100% sure, 50%% more, %", .Shown = "100% sure, 50% more, %"},
        {.Text = controls, .Shown = std::string(LastControl, 'a')},
        {.Text = "<b>Red</b> {{line.name}} </div>", .Shown = "<b>Red</b> {{line.name}} </div>"},
        // The bytes past ASCII, the name's own (a ™) and the fonts' last too.
        {.Text = "Caf\xe9 \x99 (thumbs up) :) \xff", .Shown = "Caf\xe9 \x99 (thumbs up) :) \xff"},
        {.Text = std::string(TooLong, 'x'), .Shown = longest},
        {.Text = codes, .Shown = codes.substr(0, Most)},
    }};

    for (const std::optional<MCChatKind> kind : {std::optional(MCChatKind::Said), std::optional<MCChatKind>()})
    {
        for (const MCSent& line : lines)
        {
            const MCTest::Scope scope(line.Text.substr(0, 40));
            const size_t rows = ClassicRows(chat).size();
            const size_t before = chat.Lines.size();
            guest->SendChat(me, line.Text, kind);
            REQUIRE(SettleUntil([&chat, before] { return chat.Lines.size() > before; }));
            const MCChatView::MCLine modern = MCChatView::ReadLine(chat.Lines.back());
            CHECK_EQ(modern.Name, std::string(GuestName));
            CHECK_EQ(modern.Text, MCChatView::AsUtf8(line.Shown));
            const std::vector<std::string> classic = ClassicRows(chat);
            std::string shown;
            std::ranges::for_each(classic | std::views::drop(rows), [&shown](const std::string& row) { shown += row; });
            CHECK_EQ(shown, std::format("{}: {}", GuestName, line.Shown));
            CHECK((line.Shown.size() == Most || classic.size() == rows + 1));

            // CLASSIC's: the name in its player's colour, then the text in one, all's.
            MCLogChat alone;
            alone.Lines.push_back(chat.Lines.back());
            const std::vector<MCClassicMatch::MCHistoryRun> runs = MCClassicMatch::HistoryRuns(alone, WideHistory, 0);
            REQUIRE(!runs.empty());
            CHECK(runs.back().Run.Font == WhiteFont);
            CHECK(std::ranges::is_partitioned(runs, [](const auto& piece) { return piece.Run.Font != WhiteFont; }));
        }
    }

    // MODERN's screen: each a line of its own, the words as they are.
    SwitchStyle();
    Rml::ElementList shown;
    Screen().Document()->get().QuerySelectorAll(shown, "#talk .chat-line");
    std::erase_if(shown, [](const Rml::Element* line) { return !line->IsVisible(); });
    REQUIRE_EQ(shown.size(), chat.Lines.size());

    for (size_t at = 0; at < lines.size(); ++at)
    {
        Rml::Element& row = *shown[shown.size() - lines.size() + at];
        const auto* words = dynamic_cast<const Rml::ElementText*>(row.GetChild(row.GetNumChildren() - 1));
        REQUIRE(words != nullptr);
        CHECK_EQ(words->GetText(), MCChatView::AsUtf8(lines[at].Shown));
        CHECK(row.GetScrollWidth() <= row.GetClientWidth());
    }

    SwitchStyle();

    // A game's notices, sent as its player's line or said by this game alone, with a '%' in a name.
    chat.ProcessChatString(guest->Id(), "Ace%% has left the game.", ChatToAll, MCChatKind::Notice);
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, std::string("Ace% has left the game."));
    CHECK_EQ(ClassicRows(chat).back(), std::string("Ace% has left the game."));
    chat.AddLine("Ace%% is back in the room.");
    CHECK_EQ(MCChatView::ReadLine(chat.Lines.back()).Text, std::string("Ace% is back in the room."));
    CHECK_EQ(ClassicRows(chat).back(), std::string("Ace% is back in the room."));
}

/// <summary>
/// With SMOOTH FONT off, CLASSIC's letters are drawn a little smaller than their place at 1080p and as large at 1440p: the
/// frame a window changes between them, the chat's words stand where the letters drawn end, none over the name before it
/// (each frame's check, MCTestGame::ClassicProblems).
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's chat keeps its words apart in the frame its window changes size")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    HostRoom(ResizeAddress, true);
    GHdArt = 1;
    MCRmlFlow::Menus();
    MultiPlayer()->Chat.ProcessChatString(MultiPlayer()->SessionManager->MyPlayerID, std::string(ChatLine), ChatToAll,
                                          MCChatKind::Said);
    std::vector<float> shares;

    for (const auto& [width, height] : {std::pair{1920, 1080}, std::pair{2560, 1440}, std::pair{1920, 1080},
                                        std::pair{3440, 1440}, std::pair{1500, 1000}, std::pair{3440, 1440}})
    {
        SetWindow(width, height);
        shares.push_back(MCRmlGameFonts::Lettering().Share);
    }

    CHECK(Said(ChatLine));
    CHECK(shares[0] < shares[1]);
    CHECK_EQ(shares[2], shares[0]);
}
