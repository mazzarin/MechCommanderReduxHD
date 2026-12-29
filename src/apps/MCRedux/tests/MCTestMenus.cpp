#include "stdafx.h"
#include "MCTestMenus.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCScreenChange.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignsMenu.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCGameContext.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "ui/MCRmlDialog.h"

#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <thread>

namespace MCTestGuest
{
    void Step()
    {
        constexpr uint32_t NetworkMs = 3;
        SDL_Delay(NetworkMs);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    uint32_t Settle()
    {
        constexpr int32_t Frames = 30;

        for (int32_t frame = 0; frame < Frames; frame++)
        {
            Step();
        }

        return MCScreenInput::ScreenHash();
    }

    bool SettleUntil(const std::function<bool()>& done, std::chrono::seconds longest)
    {
        const auto deadline = std::chrono::steady_clock::now() + longest;

        while (!done())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }

            Step();
        }

        return true;
    }

    void ClockFrame(std::chrono::steady_clock::time_point& last, float speed)
    {
        std::this_thread::sleep_until(last + LeastClockFrame);
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::chrono::duration<float>(now - last).count() * speed;
        last = now;
        MCTestGame::RunFrame(std::min(seconds, MCScenario::MaxFrameLength));
    }

    bool SettleAsPlayed(const std::function<bool()>& done)
    {
        constexpr float PlaySpeed = 1.0f;
        auto last = std::chrono::steady_clock::now();
        const auto deadline = last + PlayedWait;

        while (!done())
        {
            if (last >= deadline)
            {
                return false;
            }

            ClockFrame(last, PlaySpeed);
        }

        return true;
    }

    std::shared_ptr<MCFidpPlayer> PlayerNamed(std::string_view name)
    {
        for (const auto& player : MultiPlayer()->SessionManager->GetPlayers(nullptr))
        {
            if (player != nullptr && player->Name == name)
            {
                return player;
            }
        }

        return nullptr;
    }

    bool RoomShows(uint32_t id)
    {
        return GlobalLog()->Room.ShowsName(id);
    }

    bool RoomShowsReady(uint32_t id)
    {
        return RoomShows(id) && GlobalLog()->Room.ShownWithGameUp(id);
    }

    bool OnScreen(MCScreenFlow::MCScreenId screen)
    {
        return MCMenuScreens::Top() == screen;
    }

    bool InSession()
    {
        return MultiPlayer() != nullptr && MultiPlayer()->SessionManager->CurrentSession() != nullptr;
    }

    MCGuiHandle<MCGamesScreen> Games(MCGamesWhere where)
    {
        return MCGamesScreenOf(where);
    }

    bool OnGames(MCGamesWhere where)
    {
        const MCGuiHandle<MCGamesScreen> screen = MCGamesScreenOf(where);
        return screen && screen->Shown() && !MCScreenChange::HoldsInput();
    }

    bool OnLan()
    {
        return OnGames(MCGamesWhere::Lan);
    }

    bool OnInternet()
    {
        return OnGames(MCGamesWhere::Internet);
    }

    bool OnAccess()
    {
        return MCMainMenuScreens::Shown(MCMainPanel::Multiplayer) && !OnInternet() && !OnLan() &&
               !MCScreenChange::Running();
    }

    bool InRoom()
    {
        return MCMenuScreens::Top() == MCMenuScreens::Room() && RoomScreenShown();
    }

    Rml::Element* ElementOf(const MCRmlScreen& screen, const char* id)
    {
        const MCOptionalRef<Rml::ElementDocument> document = screen.Document();
        return document.has_value() ? document->get().GetElementById(id) : nullptr;
    }

    std::vector<Rml::Element*> RowsOf(const MCRmlScreen& screen, const char* id)
    {
        Rml::ElementList rows;

        if (Rml::Element* list = ElementOf(screen, id); list != nullptr)
        {
            list->GetElementsByClassName(rows, "list-row");
        }

        std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });
        return rows;
    }

    void PressDialogCancel()
    {
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressOther();
        Settle();
    }

    void RealClickOn(Rml::Element& element, uint8_t mouseButton)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Border) + element.GetBox().GetSize() / 2.0f;
        const float x = at.x / density;
        const float y = at.y / density;
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(&window);
        motion.motion.x = x;
        motion.motion.y = y;
        MCInput::HandleEvent(motion);
        Step();

        for (const bool down : {true, false})
        {
            SDL_Event button{};
            button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            button.button.windowID = SDL_GetWindowID(&window);
            button.button.button = mouseButton;
            button.button.down = down;
            button.button.clicks = 1;
            button.button.x = x;
            button.button.y = y;
            MCInput::HandleEvent(button);
            Step();
        }
    }

    void PressInRoom(const char* id)
    {
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        REQUIRE(room->Shown());
        Step();
        Rml::Element* element = ElementOf(*room, id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
        Settle();
    }

    MCMainMenuScreen& Panel(MCMainPanel panel)
    {
        const MCOptionalRef<MCMainMenuScreen> screen = MCMainMenuScreens::Screen(panel);
        REQUIRE(screen.has_value());
        return screen->get();
    }

    void ClickOn(MCMainPanel panel, const char* id)
    {
        Rml::Element* element = ElementOf(Panel(panel), id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
    }

    MCSoloScreen& SoloScreen()
    {
        const MCOptionalRef<MCSoloScreen> screen = MCSoloMenu::Screen();
        REQUIRE(screen.has_value());
        return screen->get();
    }

    bool OnSolo()
    {
        const MCOptionalRef<MCSoloScreen> screen = MCSoloMenu::Screen();

        if (!screen.has_value() || !screen->get().Shown() || MCScreenChange::Running())
        {
            return false;
        }

        const MCOptionalRef<MCRmlScreen> top = screen->get().Layer().Top();
        return top.has_value() && &top->get() == &screen->get();
    }

    void ClickSolo(const char* id)
    {
        Rml::Element* element = ElementOf(SoloScreen(), id);
        REQUIRE(element != nullptr);
        RealClickOn(*element);
    }

    void ChooseSolo(std::string_view name)
    {
        MCSoloScreen& solo = SoloScreen();
        const auto found = std::ranges::find(solo.Choices(), name, &MCSoloScreen::MCChoice::Name);
        REQUIRE(found != solo.Choices().end());
        solo.Choose(static_cast<int>(found - solo.Choices().begin()));
    }

    void PressInternet()
    {
        ClickOn(MCMainPanel::Multiplayer, "internet");
    }

    void PressLan()
    {
        ClickOn(MCMainPanel::Multiplayer, "lan");
    }

    std::string HostFrom(MCGamesScreen& screen, bool isPublic)
    {
        screen.PressHost();
        REQUIRE(screen.HostWindow());
        MCHostWindow::MCHost host = screen.HostWindow()->Choices();
        host.MaxPlayers = HostedPlayers;
        host.Public = isPublic;
        screen.HostWindow()->SetChoices(host);
        screen.HostWindow()->PressHost();
        REQUIRE(SettleUntil(InRoom));
        return host.GameName;
    }

    void OpenLan()
    {
        MCMainMenuModel::SetNetworkForTests(true);
        MCMainMenuScreens::ShowNow(MCMainPanel::Multiplayer);
        const bool access = SettleUntil(OnAccess);
        MCMainMenuModel::SetNetworkForTests(std::nullopt);
        REQUIRE(access);
        PressLan();
        REQUIRE(SettleUntil(OnLan));
    }

    bool OnMainMenu()
    {
        return MCMainMenuScreens::MainOnTop() && !MCScreenChange::Running();
    }

    void RealType(std::string_view text)
    {
        SendText(text);
        Step();
    }

    void SendText(std::string_view text)
    {
        const std::string typed(text);
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
        event.text.text = typed.c_str();
        MCInput::HandleEvent(event);
    }

    std::string DialogText()
    {
        return MCRmlDialogs::Shown() ? MCRmlDialogs::Dialog()->Said().Text : std::string();
    }

    void PressDialogOk()
    {
        REQUIRE(MCRmlDialogs::Shown());
        MCRmlDialogs::Dialog()->PressMain();
        Settle();
    }

    void HostOnLan(std::string_view player, std::string_view gameName, int32_t maxPlayers)
    {
        REQUIRE(OnLan());
        MCGamesScreen& lan = *Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(player));
        lan.PressHost();
        REQUIRE(lan.HostWindow());
        lan.HostWindow()->SetChoices({.GameName = std::string(gameName), .MaxPlayers = maxPlayers});
        lan.HostWindow()->PressHost();
    }

    void HostFromLan(std::string_view address, std::string_view player, std::string_view gameName, int32_t maxPlayers)
    {
        REQUIRE(OnLan());
        MultiPlayer()->SessionManager->ConnectTcp(std::string(address));
        HostOnLan(player, gameName, maxPlayers);
    }

    MCGamesScreen& ListOnLan(std::string_view port, std::string_view name)
    {
        REQUIRE(OnLan());
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.ConnectTcp(std::format("127.0.0.1:{}", port));
        MCGamesScreen& lan = *Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(name));
        REQUIRE(SettleUntil([&] { return !lan.Seen().Rows.empty(); }));
        return lan;
    }

    void JoinLanRow(MCGamesScreen& lan, int32_t row)
    {
        lan.PickRow(row);
        REQUIRE(lan.Seen().CanJoin);
        lan.PressJoin();
        REQUIRE(SettleUntil([] { return OnScreen(MCMenuScreens::Room()) && InSession(); }));
        Settle();
    }

    void JoinFromLan(std::string_view port, std::string_view name)
    {
        JoinLanRow(ListOnLan(port, name), 0);
    }

    void NewFromCampaigns(std::string_view package, MCSaves::MCCampaign campaign)
    {
        MCCampaignsMenu::Open();
        Settle();
        const MCOptionalRef<MCCampaignsScreen> screen = MCCampaignsMenu::Screen();
        REQUIRE(screen.has_value());
        const std::vector<MCMainMenuModel::MCCampaignEntry>& campaigns = screen->get().Campaigns();
        const auto found = std::ranges::find_if(campaigns, [&](const MCMainMenuModel::MCCampaignEntry& entry)
                                                { return entry.Package == package && entry.Campaign == campaign; });
        REQUIRE(found != campaigns.end());
        screen->get().Pick(static_cast<int>(found - campaigns.begin()));
        std::cout << std::format("  CAMPAIGNS: {} picked ({})\n", found->Name, found->Line());
        screen->get().PressNew();
        Settle();
    }
}
