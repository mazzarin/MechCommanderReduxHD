#include "stdafx.h"
#include "logistics/MCCoopHostWindow.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCGamesScreen.h"
#include "logistics/MCInternetMenu.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCRegistrySettings.h"
#include "main/MCFanCampaign.h"
#include "main/MCLogistics.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCMultiPlayer.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>

namespace
{
    constexpr const char* WindowDocument = "coop_host.rml";
    constexpr const char* ModelName = "coop_host";
    /// <summary>The document's places (ui/coop_host.rml).</summary>
    constexpr const char* RowsId = "coop-rows";
    constexpr const char* RowClass = "list-row";
    constexpr const char* WhereId = "where";
    constexpr const char* WhoId = "who";
    constexpr const char* PlayerId = "player-name";
    constexpr const char* NameId = "game-name";
    constexpr const char* CancelId = "cancel";
    constexpr const char* DeleteId = "delete";
    constexpr const char* HostId = "host";
    /// <summary>The look's class for a button that's off.</summary>
    constexpr const char* OffClass = "off";
    constexpr const char* ValueAttribute = "value";
    /// <summary>WHERE's and WHO CAN JOIN's choices, in their switches' order.</summary>
    constexpr int InternetChoice = 0;
    constexpr int LanChoice = 1;
    constexpr int PublicChoice = 0;
    constexpr int PrivateChoice = 1;
    /// <summary>The hint line's keys.</summary>
    constexpr std::string_view EnterKey = "ENTER";
    constexpr std::string_view EscapeKey = "ESC";
    constexpr std::string_view DeleteKey = "DEL";
    constexpr std::string_view HostWord = "Host game";
    constexpr std::string_view CancelWord = "Cancel";
    constexpr std::string_view OkWord = "OK";
    /// <summary>The change of screen HOST GAME runs in (the frame log's and the tests' name).</summary>
    constexpr const char* HostChange = "co-op host";

    /// <summary>The tests' LAN address (MCCoopHostMenu::SetLanAddressForTests).</summary>
    std::optional<std::string>& LanAddressForTests()
    {
        static std::optional<std::string> address;
        return address;
    }

    /// <summary>
    /// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): the tech base of a new campaign the window hosts, as it was opened
    /// (none: Preferences').
    /// </summary>
    std::optional<bool>& NewAllTech()
    {
        static std::optional<bool> allTech;
        return allTech;
    }

    MCGuiHandle<MCCoopHostWindow>& TheWindow()
    {
        static MCGuiHandle<MCCoopHostWindow> window;
        return window;
    }

    /// <summary>
    /// Whether co-op can host under <paramref name="name"/>, a player's as typed: more than spaces, one a seat's name can
    /// be (the guests' games drop a seat table with a double quote in it, and none could take a seat), and short enough
    /// to be remembered (the games screen hosts under the name remembered).
    /// </summary>
    bool CanHostAs(std::string_view name)
    {
        return MCHostWindow::Named(name) && MCCoopNameHolds(name) && KeepsPlayerName(name);
    }

    /// <summary>
    /// The room is up: the co-op campaign hosted in it (<paramref name="campaign"/>'s, or package
    /// <paramref name="package"/>'s: its copy <paramref name="kept"/>, or a new one), or the room says why not.
    /// </summary>
    void HostInRoom(MCSaves::MCCampaign campaign, const std::optional<std::string>& kept,
                    const std::optional<std::string>& package)
    {
        if (MCCoopSession::HostInRoom(MCSaves::StartFileOf(campaign), kept, NewAllTech(), package))
        {
            return;
        }

        const std::string title = MCCoopRows::TitleOf(campaign, package);
        SDL_Log("Co-op: HOST GAME's room is up, but %s's co-op campaign (%s) isn't hosted in it", title.c_str(),
                kept.has_value() ? kept->c_str() : "a new one");
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        MCRmlDialogs::Show(MCRmlDialog::MCSay{.Eyebrow = logistics != nullptr ? logistics->Room.Name() : std::string(),
                                              .Text = std::format(MCCoopHostMenu::NotHostedFormat, title),
                                              .Main = std::string(OkWord),
                                              .UntilAnswered = true});
    }
}

// MCCoopHostWindow

MCCoopHostWindow::MCCoopHostWindow()
{
    SetDocument(WindowDocument);
    Modal = true;
    Keys = {{std::string(EnterKey), std::string(HostWord)}, {std::string(EscapeKey), std::string(CancelWord)}};
    Back = [this] { PressCancel(); };
    // An internet game where this build plays them, as INTERNET leads MULTIPLAYER; LAN where it doesn't.
    _Last.Where = HasInternetGames() ? MCGamesWhere::Internet : MCGamesWhere::Lan;
    _Internet = _Last.Where == MCGamesWhere::Internet;
}

MCCoopHostWindow::~MCCoopHostWindow() = default;

void MCCoopHostWindow::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, ModelName);
    MCRmlModel& model = *_Model;
    model.Value("eyebrow", _Eyebrow);
    model.Value("picked", _Picked);
    model.Value("internet", _Internet);
    model.Value("can_delete", _CanDelete);
    model.List("rows", _Rows, std::pair{"name", &MCCoopRow::Name}, std::pair{"line", &MCCoopRow::Line});
    model.Event("pick",
                [this](const Rml::VariantList& arguments)
                {
                    if (!arguments.empty())
                    {
                        Pick(arguments.front().Get<int>());
                    }
                });
}

void MCCoopHostWindow::OnLoaded(Rml::ElementDocument& /*document*/)
{
    OnClick(CancelId, [this] { PressCancel(); });
    OnClick(DeleteId, [this] { PressDelete(); });
    OnClick(HostId, [this] { PressHost(); });
    // HOST GAME follows the name, a letter at a time.
    Listen(PlayerId, Rml::EventId::Change, [this](Rml::Event&) { ShowHost(); });
    // WHO CAN JOIN for an internet game alone: a LAN game is this network's, with no one else to keep out.
    OnChange(WhereId,
             [this](int choice)
             {
                 _Internet = choice == InternetChoice;
                 Changed();
             });
}

MCOptionalRef<Rml::Element> MCCoopHostWindow::FirstFocus(Rml::ElementDocument& document)
{
    // No name yet, or none co-op can host under: its box, which HOST GAME waits on (as INTERNET's).
    if (Rml::Element* name = document.GetElementById(PlayerId);
        name != nullptr && !CanHostAs(SavedPlayerName().value_or(std::string())))
    {
        return *name;
    }

    Rml::ElementList rows;

    if (Rml::Element* list = document.GetElementById(RowsId); list != nullptr)
    {
        list->GetElementsByClassName(rows, RowClass);
    }

    // The list's rows as RmlUi made them from the model (its template, hidden, left out).
    std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });

    if (_Picked >= 0 && static_cast<size_t>(_Picked) < rows.size())
    {
        Rml::Element& row = *rows[static_cast<size_t>(_Picked)];
        row.ScrollIntoView(Rml::ScrollAlignment::Nearest);
        return row;
    }

    return MCRmlScreen::FirstFocus(document);
}

void MCCoopHostWindow::OpenFor(MCSaves::MCCampaign campaign, std::optional<std::string> pick,
                               std::optional<std::string> package)
{
    const MCChoices last = Document().has_value() ? Choices() : _Last;
    _Campaign = campaign;
    _Package = std::move(package);
    _Eyebrow = std::format(MCCoopHostMenu::EyebrowFormat, MCCoopRows::TitleOf(_Campaign, _Package));
    ReadRows(pick);
    _Internet = last.Where == MCGamesWhere::Internet;
    // The models in before the document reads them (its first opening) or before it shows (the focus on the pick).
    Changed();

    if (!Document().has_value())
    {
        if (const auto opened = Open(); !opened)
        {
            MCRmlFlow::Broken(std::format("the co-op HOST GAME window can't open: {}", opened.error()));
        }
    }
    else
    {
        Show();
    }

    const std::string player = SavedPlayerName().value_or(std::string());
    SetChoices(MCChoices{.Where = last.Where,
                         .PlayerName = player,
                         .GameName = MCHostWindow::OfferedName(player),
                         .Public = last.Public});
}

MCCoopHostWindow::MCChoices MCCoopHostWindow::Choices() const
{
    MCChoices choices = _Last;
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return choices;
    }

    if (Rml::Element* where = document->get().GetElementById(WhereId); where != nullptr)
    {
        choices.Where = MCRmlKit::Choice(*where) == LanChoice ? MCGamesWhere::Lan : MCGamesWhere::Internet;
    }

    if (Rml::Element* player = document->get().GetElementById(PlayerId); player != nullptr)
    {
        choices.PlayerName = player->GetAttribute<Rml::String>(ValueAttribute, "");
    }

    if (Rml::Element* name = document->get().GetElementById(NameId); name != nullptr)
    {
        choices.GameName = name->GetAttribute<Rml::String>(ValueAttribute, "");
    }

    if (Rml::Element* who = document->get().GetElementById(WhoId); who != nullptr)
    {
        choices.Public = MCRmlKit::Choice(*who) == PublicChoice;
    }

    return choices;
}

void MCCoopHostWindow::SetChoices(const MCChoices& choices)
{
    _Last = choices;
    _Internet = choices.Where == MCGamesWhere::Internet;
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (document.has_value())
    {
        if (Rml::Element* where = document->get().GetElementById(WhereId); where != nullptr)
        {
            MCRmlKit::SetChoice(*where, _Internet ? InternetChoice : LanChoice);
        }

        if (Rml::Element* player = document->get().GetElementById(PlayerId); player != nullptr)
        {
            player->SetAttribute(ValueAttribute, choices.PlayerName);
        }

        if (Rml::Element* name = document->get().GetElementById(NameId); name != nullptr)
        {
            name->SetAttribute(ValueAttribute, choices.GameName);
        }

        if (Rml::Element* who = document->get().GetElementById(WhoId); who != nullptr)
        {
            MCRmlKit::SetChoice(*who, choices.Public ? PublicChoice : PrivateChoice);
        }
    }

    ShowHost();
    Changed();
}

void MCCoopHostWindow::Pick(int row)
{
    const int picked = row >= 0 && static_cast<size_t>(row) < _Rows.size() ? row : -1;

    if (picked == _Picked)
    {
        return;
    }

    _Picked = picked;
    ShowDelete();
    Changed();
}

void MCCoopHostWindow::ReadRows(const std::optional<std::string>& pick)
{
    _Rows = MCCoopRows::RowsOf(_Campaign, MCCoopCampaign::Copies(_Package), _Package);
    const auto picked = pick.has_value() ? std::ranges::find(_Rows, pick, &MCCoopRow::Id) : _Rows.end();
    _Picked = picked != _Rows.end() ? static_cast<int>(picked - _Rows.begin()) : 0;
    ShowDelete();
}

void MCCoopHostWindow::ShowDelete()
{
    _CanDelete = _Picked >= 0 && static_cast<size_t>(_Picked) < _Rows.size() &&
                 _Rows[static_cast<size_t>(_Picked)].Id.has_value();
    Keys = {{std::string(EnterKey), std::string(HostWord)}};

    if (_CanDelete)
    {
        Keys.push_back({std::string(DeleteKey), std::string(MCCoopHostMenu::DeleteWord)});
    }

    Keys.push_back({std::string(EscapeKey), std::string(CancelWord)});

    if (Document().has_value())
    {
        ShowKeys();
    }
}

void MCCoopHostWindow::ShowHost()
{
    if (const MCOptionalRef<Rml::Element> host = ElementById(HostId); host.has_value())
    {
        host->get().SetClass(OffClass, !CanHostAs(Choices().PlayerName));
    }
}

void MCCoopHostWindow::PressDelete()
{
    if (!_CanDelete || _Picked < 0 || static_cast<size_t>(_Picked) >= _Rows.size())
    {
        return;
    }

    const std::string id = *_Rows[static_cast<size_t>(_Picked)].Id;
    const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies(_Package);
    const auto copy = std::ranges::find(copies, id, &MCCoopCopy::Id);

    if (copy == copies.end())
    {
        SDL_Log("Co-op: HOST GAME's DELETE on campaign %s, whose copy is gone; its rows read again", id.c_str());
        ReadRows(std::nullopt);
        Changed();
        return;
    }

    // LOAD GAME's question for a save: the mission it stands before, its players and when it was saved.
    const MCSaves::MCSave mission = MCCoopRows::MissionOf(*copy);
    const std::string players = MCCoopRows::PlayersOf(*copy);
    const std::string date = copy->Saved != 0 ? MCSaves::Game().DateSentence(copy->Saved) : std::string();
    Say(MCSavesDialog::MCSay{
        .Question = std::string(MCCoopHostMenu::DeleteQuestion),
        .First = mission.Read
                     ? std::vformat(MCCoopHostMenu::MissionFormat,
                                    std::make_format_args(mission.Operation, mission.Mission, mission.MissionName))
                     : std::string(),
        .Second = date.empty() ? std::vformat(MCCoopHostMenu::WhoFormat, std::make_format_args(players))
                               : std::vformat(MCCoopHostMenu::WhenFormat, std::make_format_args(players, date)),
        .Answer = std::string(MCCoopHostMenu::DeleteWord),
        .Asks = true,
        .Answered =
            [this, id]
        {
            // The row after it picked in its place, as LOAD GAME picks after a DELETE: a new campaign's row is always
            // last, so a copy's always has one after it.
            const auto row = std::ranges::find(_Rows, std::optional(id), &MCCoopRow::Id);
            const int after = static_cast<int>(row - _Rows.begin());

            if (!MCCoopCampaign::DeleteCopy(id, _Package))
            {
                // Still there: its row kept picked, and the window says so.
                ReadRows(id);
                Changed();
                Say(MCSavesDialog::MCSay{.Question = std::string(MCCoopHostMenu::DeleteFailedText),
                                         .Answer = std::string(OkWord)});
                return;
            }

            ReadRows(std::nullopt);
            _Picked = std::min(after, static_cast<int>(_Rows.size()) - 1);
            ShowDelete();
            Changed();
        },
    });
}

void MCCoopHostWindow::Say(MCSavesDialog::MCSay say)
{
    if (!_Dialog)
    {
        _Dialog = Layer().CreateChild<MCSavesDialog>([](MCSavesDialog&) {});
    }

    _Dialog->Ask(std::move(say));
}

bool MCCoopHostWindow::OnKey(int key, int /*modifiers*/)
{
    if (key == Rml::Input::KI_DELETE)
    {
        PressDelete();
        return true;
    }

    return false;
}

void MCCoopHostWindow::PressHost()
{
    if (_Picked < 0 || static_cast<size_t>(_Picked) >= _Rows.size())
    {
        return;
    }

    MCChoices choices = Choices();

    if (!CanHostAs(choices.PlayerName))
    {
        return;
    }

    choices.GameName = MCHostWindow::HostedName(choices.GameName);

    // Port-only (Redux HD): an offensive name, the player's or the game's, is said so, nothing saved or hosted.
    if (MCHostWindow::RefusesPlayer(choices.PlayerName, _Eyebrow, TypeAgainIn(PlayerId)) ||
        MCHostWindow::RefusesGame(choices.GameName, choices.Where == MCGamesWhere::Internet && choices.Public, _Eyebrow,
                                  TypeAgainIn(NameId)))
    {
        return;
    }

    // Remembered, as INTERNET's HOST GAME keeps it: the games screen hosts under the name remembered.
    SaveUserName(choices.PlayerName);
    _Last = choices;
    SDL_Log("Co-op: HOST GAME hosts %s's %s as \"%s\" on %s", MCCoopRows::TitleOf(_Campaign, _Package).c_str(),
            _Rows[static_cast<size_t>(_Picked)].Id.value_or("new campaign").c_str(), choices.GameName.c_str(),
            choices.Where == MCGamesWhere::Internet ? "the internet" : "LAN");
    MCCoopHostMenu::Host(_Campaign, _Rows[static_cast<size_t>(_Picked)].Id, choices, _Package);
}

void MCCoopHostWindow::PressCancel()
{
    _Last = Choices();
    Hide();
}

void MCCoopHostWindow::Changed()
{
    if (_Model != nullptr)
    {
        _Model->Changed();
    }
}

void MCCoopHostWindow::OnDestroy()
{
    if (_Dialog)
    {
        _Dialog->Close();
    }

    _Model.reset();
    MCRmlScreen::OnDestroy();
}

// MCCoopHostMenu

void MCCoopHostMenu::Open(MCRmlLayer& layer, MCSaves::MCCampaign campaign, std::optional<std::string> pick,
                          std::optional<bool> allTech, std::optional<std::string> package)
{
    NewAllTech() = allTech;

    if (const std::shared_ptr<MCCoopHostWindow> window = TheWindow().Lock();
        window == nullptr || window->WasDestroyed())
    {
        TheWindow() = layer.CreateChild<MCCoopHostWindow>([](MCCoopHostWindow&) {});
    }

    TheWindow()->OpenFor(campaign, std::move(pick), std::move(package));
}

MCGuiHandle<MCCoopHostWindow> MCCoopHostMenu::Window()
{
    const std::shared_ptr<MCCoopHostWindow> window = TheWindow().Lock();
    return window != nullptr && !window->WasDestroyed() ? TheWindow() : MCGuiHandle<MCCoopHostWindow>{};
}

void MCCoopHostMenu::Host(MCSaves::MCCampaign campaign, std::optional<std::string> kept,
                          const MCCoopHostWindow::MCChoices& choices, std::optional<std::string> package)
{
    const bool internet = choices.Where == MCGamesWhere::Internet;
    // Landing on the games with MULTIPLAYER ACCESS and the main menu under them, as a room's way back finds them; a LAN
    // room comes up in the same change, over them.
    MCScreenFlow::Land(MCMenuScreens::GamesStack(internet, !internet));
    MCScreenFlow::Change(
        HostChange,
        [campaign, kept = std::move(kept), choices, package = std::move(package), internet]
        {
            if (const MCGuiHandle<MCCoopHostWindow> window = Window(); window)
            {
                window->Hide();
            }

            if (const MCOptionalRef<const MCScreenFlow::MCScreenKind> shown = MCScreenFlow::Kind(MCScreenFlow::Shown());
                shown.has_value() && shown->get().Hide != nullptr)
            {
                shown->get().Hide();
            }

            // MULTIPLAYER's way in (logistics/MCMainMenuScreen): the release's own data, the multiplayer game made. A fan
            // campaign's are laid over them once its room is up (MCCoopSession::HostInRoom).
            if (MCFanCampaign::Change(std::nullopt))
            {
                MCFanCampaign::Shown();
            }

            MCMainMenuModel::EnterMultiplayer();
            ShowGamesNow(choices.Where);
            const MCGuiHandle<MCGamesScreen> games = MCGamesScreenOf(choices.Where);

            if (const std::optional<std::string>& address = LanAddressForTests();
                !internet && address.has_value() && MultiPlayer() != nullptr &&
                MultiPlayer()->SessionManager != nullptr)
            {
                MultiPlayer()->SessionManager->ConnectTcp(*address);
            }

            if (!games || MCFanCampaign::InPlayId().has_value())
            {
                SDL_Log("Co-op: HOST GAME's games screen can't host (%s)",
                        games ? "a fan campaign's data still plays" : "it wasn't made");
                MCScreenFlow::Land(MCMenuScreens::GamesStack(internet, false));
                return;
            }

            games->HostFor(MCHostWindow::MCHost{.GameName = choices.GameName,
                                                .MaxPlayers = static_cast<int32_t>(MCCoopCampaign::MostSeats),
                                                .Public = internet && choices.Public},
                           [campaign, kept, package] { HostInRoom(campaign, kept, package); });

            // The room not up here (an internet game's, its wait to come; a LAN game refused): the games on top.
            if (MCMenuScreens::Top() != MCMenuScreens::Room())
            {
                MCScreenFlow::Land(MCMenuScreens::GamesStack(internet, false));
            }
        });
}

void MCCoopHostMenu::SetLanAddressForTests(std::optional<std::string> address)
{
    LanAddressForTests() = std::move(address);
}
