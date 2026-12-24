#include "stdafx.h"
#include "main/MCTelemetry.h"
#include "logistics/MCRoomScreen.h"
#include "gui/MCFontGlyphs.h"
#include "gui/MCScreenFlow.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCChooseCampaignWindow.h"
#include "logistics/MCChooseMapWindow.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMatchOptionRows.h"
#include "logistics/MCMatchOptionsWindow.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCUpdateModel.h"
#include "logistics/MCUpdateScreen.h"
#include "main/MCGameSession.h"
#include "main/MCLogistics.h"
#include "network/MCGamesList.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCMcoSeats.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRemove.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>

namespace
{
    constexpr const char* RoomDocument = "room.rml";
    constexpr const char* ModelName = "room";

    constexpr std::string_view InternetPlace = "Internet";
    constexpr std::string_view LanPlace = "LAN";
    constexpr std::string_view LauncherPlace = "Multiplayer";
    constexpr std::string_view PublicAccess = "Public";
    constexpr std::string_view PrivateAccess = "Private";
    constexpr std::string_view LanAccess = "On this network";
    constexpr std::string_view InnerSphereName = "Inner Sphere";
    constexpr std::string_view ClanName = "Clan";
    constexpr std::string_view AllTechName = "All tech";
    constexpr std::string_view OpenPlace = "Open";
    constexpr std::string_view HostMark = " (host)";
    constexpr std::string_view ViewWord = "View";
    constexpr std::string_view ChangeWord = "Change";
    constexpr std::string_view TimeLimitFormat = "Time limit {}.";
    constexpr std::string_view NoTimeLimit = "0:00";
    constexpr std::string_view ToPlanning = "to begin planning.";
    constexpr std::string_view ToChoose = "to choose a map and the teams.";
    constexpr std::string_view ToChooseMap = "to choose a map.";
    constexpr std::string_view ToChooseTeams = "to choose the teams.";
    constexpr std::string_view AllWeaponsFormat = "All {}";
    constexpr std::string_view SomeWeaponsFormat = "{} of {}";
    /// <summary>The host's button at the foot: BEGIN PLANNING, or LET IN while anyone waits on MCO.</summary>
    constexpr std::string_view BeginWord = "Begin planning";
    constexpr std::string_view LetInWord = "Let in";
    /// <summary>Port-only (Redux HD; SPEC-mco-hosting.md's "In the room"): MCO's waiting players' cards and lines.</summary>
    constexpr std::string_view WaitingMark = "Waiting";
    constexpr std::string_view NotReadyMark = "Waiting, not ready";
    constexpr std::string_view WaitingSeenFormat = "{} | {}";
    constexpr std::string_view OneWaitsFormat = "{} is waiting in MechCommander Online.";
    constexpr std::string_view SomeWaitFormat = "{} are waiting in MechCommander Online.";
    constexpr std::string_view GetReadyFormat = "Waiting for {} to get ready.";
    constexpr std::string_view LetInFailedFormat = "Couldn't let {} in. Try again.";
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): the host's REMOVE on another player's card (room.rml's
    /// removable cards in the teams' column: a player's id, or MCO's waiting player's name), asked first.
    /// </summary>
    constexpr const char* TeamsId = "teams";
    constexpr const char* RemovableClass = "removable";
    constexpr const char* RemoveAttribute = "data-remove";
    constexpr const char* RemoveNameAttribute = "data-remove-name";
    constexpr const char* RemoveSeatAttribute = "data-remove-seat";
    /// <summary>REMOVE's question names the player and how long they're kept out (MCRemove::KeptOutFor, every side's).</summary>
    constexpr std::string_view RemoveQuestionFormat = "Remove {} from the game? They can't come back for {} minutes.";
    static_assert(MCRemove::KeptOutFor > std::chrono::minutes(1), "REMOVE's question says the minutes in the plural");
    constexpr std::string_view RemoveWord = "Remove";
    /// <summary>Port-only (Redux HD; SPEC-mco-hosting.md): an MCO player's request for the room, put to its host.</summary>
    constexpr std::string_view HostAskFormat = "{} asks to host the room.";
    constexpr std::string_view AcceptWord = "Accept";
    constexpr std::string_view DeclineWord = "Decline";
    /// <summary>The asker when MCO's name for it has nothing printable.</summary>
    constexpr std::string_view SomePlayer = "A player";
    /// <summary>RmlUi's mouse buttons' numbers: the right one's.</summary>
    constexpr int RightButton = 1;
    /// <summary>The hint line's keys: ENTER says the chat's line, or removes the player whose card has the keys.</summary>
    constexpr std::string_view EnterKey = "ENTER";
    constexpr std::string_view EscapeKey = "ESC";
    constexpr std::string_view SayWord = "Say";
    constexpr std::string_view LeaveWord = "Leave";
    /// <summary>Port-only (Redux HD): the answer to the room's sentence when a co-op campaign chosen can't be hosted.</summary>
    constexpr std::string_view OkWord = "OK";

    /// <summary>The kit's choices of the tech base switch: Inner Sphere, then Clan.</summary>
    constexpr int AllTechChoice = 0;
    constexpr int InnerSphereChoice = 1;
    constexpr int ClanChoice = 2;

    /// <summary>The tech base switch's choice for <paramref name="techBase"/> (MCTechBase), and back.</summary>
    constexpr int ChoiceOf(int8_t techBase)
    {
        return techBase == MCRoomModel::All    ? AllTechChoice
               : techBase == MCRoomModel::Clan ? ClanChoice
                                               : InnerSphereChoice;
    }

    constexpr int8_t TechBaseOf(int choice)
    {
        return choice == AllTechChoice ? MCRoomModel::All
               : choice == ClanChoice  ? MCRoomModel::Clan
                                       : MCRoomModel::InnerSphere;
    }

    /// <summary>The chat's switch: Team, then All.</summary>
    constexpr int TeamChoice = 0;
    constexpr int AllChoice = 1;

    constexpr std::array<const char*, 2> TechIds = {"tech1", "tech2"};
    constexpr std::array<const char*, 2> PointsIds = {"points1", "points2"};
    constexpr const char* SayId = "say";
    /// <summary>The map's description's scroller (room.rml's).</summary>
    constexpr const char* MapWordsId = "map-words";
    constexpr const char* ToId = "to";
    constexpr const char* ValueAttribute = "value";

    MCRoomModel& Room()
    {
        return GlobalLog()->Room;
    }

    /// <summary>The 1998 dialog's capitals in sentence case ("MOST SKILLED PILOT": "Most skilled pilot").</summary>
    std::string Sentence(std::string_view text)
    {
        return MCRmlDialogs::AsSentence(text);
    }

    /// <summary>The most points the 1998 room's RP box holds (seven digits: MCSessionScreen's InitBuffer(8)).</summary>
    constexpr int64_t MostPoints = 9'999'999;

    /// <summary>
    /// The points typed (commas and spaces skipped); none when it holds no digit or more than the 1998 RP box holds,
    /// which its tick would read back cut to seven digits.
    /// </summary>
    std::optional<int32_t> Ungrouped(std::string_view typed)
    {
        int64_t points = 0;
        bool any = false;

        for (const char c : typed)
        {
            if (c == ',' || c == ' ')
            {
                continue;
            }

            if (c < '0' || c > '9')
            {
                return std::nullopt;
            }

            points = points * 10 + (c - '0');
            any = true;

            if (points > MostPoints)
            {
                return std::nullopt;
            }
        }

        return any ? std::optional(static_cast<int32_t>(points)) : std::nullopt;
    }

    /// <summary>The place in <paramref name="now"/> after as many digits as <paramref name="at"/> stood after in <paramref name="was"/>.</summary>
    int AmongDigits(std::string_view was, int at, std::string_view now)
    {
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        auto left = std::ranges::count_if(was.substr(0, static_cast<size_t>(std::max(at, 0))), digit);
        size_t place = 0;

        for (; place < now.size() && left > 0; ++place)
        {
            left -= digit(now[place]) ? 1 : 0;
        }

        return static_cast<int>(place);
    }

    /// <summary>The option row's value's name, as it shows ("Mission's", "On").</summary>
    std::string ValueName(const MCOptionRow& row)
    {
        if (!row.Value.has_value())
        {
            return {};
        }

        const int value = row.Value->get();
        const auto found = std::ranges::find(row.Choices, value, &MCOptionChoice::Value);
        return found != row.Choices.end() ? Sentence(MCChoiceName(*found)) : std::to_string(value);
    }
}

namespace
{
    /// <summary>A co-op guest's foot line in CLASSIC's room: the host, then what it's waited for ("to begin planning").</summary>
    constexpr std::string_view WaitingForFormat = "Waiting for {} {}";

    /// <summary>
    /// <paramref name="text"/> (UTF-8) in 1998's capitals; Port fix: a name's accented letters too (MCUpperText), as the
    /// players away are named ("RENé™" otherwise, the 21 Dec review).
    /// </summary>
    std::string Capitals(std::string_view text)
    {
        return MCUpperText(text);
    }

    /// <summary>
    /// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the room's document: release 12's (MCRoomClassic)
    /// under CLASSIC, the remade one under MODERN.
    /// </summary>
    const char* DocumentNow()
    {
        return MCMenusStyle::Classic() ? MCRoomClassic::Document : RoomDocument;
    }
}

std::string MCRoomScreen::StyleDocument() const
{
    return DocumentNow();
}

void MCRoomScreen::OnStyleLeft()
{
    const auto* say = dynamic_cast<const Rml::ElementFormControlInput*>(_SayBox.get());
    // CLASSIC's MATCH OPTIONS tab, kept for the way back while MODERN's window stays shut (a co-op campaign's options,
    // its DIFFICULTY, are CLASSIC's tab alone); MODERN's window open, CLASSIC's tab is in front.
    const bool modernOptions = _StyleKept.Options || MatchOptionsWindowShown();
    _StyleKept = {.Typed = say != nullptr ? say->GetValue() : Rml::String(),
                  .Typing = Typing(),
                  .ToTeam = ToTeam(),
                  .Options = _Classic != nullptr ? _Classic->Seen().OptionsFront : modernOptions};
    _StyleKept.Typing = TypingOr(std::move(_StyleKept.Typing), SayId, _StyleKept.Typed);

    if (const size_t at = MCRoomClassic::PointsAt(_StyleKept.Typing.Id); at < PointsIds.size())
    {
        _StyleKept.Typing.Id = PointsIds[at];
    }

    _Dragged.reset();
    _PointsJustFocused.reset();

    if (_Classic != nullptr)
    {
        _Classic->Unbind();
        _ParkedClassic = std::move(_Classic);
    }
    else if (MatchOptionsWindowShown())
    {
        // CLASSIC's is a tab of the room's.
        MatchOptionsWindow()->Hide();
    }

    _Model.reset();
    _TechBoxes = {};
    _PointsBoxes = {};
    _ToSwitch = {};
    _SayBox = {};
}

void MCRoomScreen::OnStyleTaken(bool shown)
{
    if (shown)
    {
        // CLASSIC's points boxes have ids of their own.
        const auto points = std::ranges::find(PointsIds, _StyleKept.Typing.Id);
        const bool classicPoints = _Classic != nullptr && points != PointsIds.end();

        // MODERN's figures have commas, CLASSIC's none: the caret among the same digits.
        if (points != PointsIds.end())
        {
            const int8_t team = points == PointsIds.begin() ? MCRoomModel::Team1 : MCRoomModel::Team2;
            const std::string now =
                _Classic != nullptr ? std::to_string(Room().Points(team)) : MCGroupedPoints(Room().Points(team));
            _StyleKept.Typing.From = AmongDigits(_StyleKept.Typing.Words, _StyleKept.Typing.From, now);
            _StyleKept.Typing.To = AmongDigits(_StyleKept.Typing.Words, _StyleKept.Typing.To, now);
        }

        // Port-only (the user's, 13 Dec): MODERN's room comes up with MATCH OPTIONS shut, whatever CLASSIC had in front;
        // CHANGE opens it.
        TakeTyping(classicPoints ? MCRoomClassic::PointsId(static_cast<size_t>(points - PointsIds.begin()))
                                 : _StyleKept.Typing.Id,
                   _StyleKept.Typing);
        return;
    }

    if (auto* say = dynamic_cast<Rml::ElementFormControlInput*>(_SayBox.get()); say != nullptr)
    {
        say->SetValue(_StyleKept.Typed);
    }

    if (Rml::Element* to = _ToSwitch.get(); to != nullptr)
    {
        MCRmlKit::SetChoice(*to, _StyleKept.ToTeam ? TeamChoice : AllChoice);
    }

    if (_Classic != nullptr)
    {
        _Classic->Take(_StyleKept.Options, _StyleKept.ToTeam, _StyleKept.Typed);
    }

    // The room's model goes with logistics.
    if (GlobalLog() == nullptr || _Model == nullptr)
    {
        return;
    }

    _Chat.Forget();
    ShowRoom();
    ShowControls();

    if (_Classic != nullptr)
    {
        _Classic->Show(*_Model, ClassicFoot());
    }

    _Model->Changed();
}

MCRoomScreen::MCRoomScreen()
{
    SetDocument(DocumentNow());
    Keys = {{std::string(EnterKey), std::string(SayWord)}, {std::string(EscapeKey), std::string(LeaveWord)}};
    Back = [] { MCScreenFlow::Back(); };
}

MCRoomScreen::~MCRoomScreen() = default;

void MCRoomScreen::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, ModelName);
    MCRmlModel& model = *_Model;
    model.Value("eyebrow", _Eyebrow);
    model.Value("name", _Name);
    model.Value("access", _Access);
    model.Value("code", _Code);
    model.Value("count", _Count);
    model.Value("most", _Most);
    model.Value("hosting", _Hosting);
    model.Value("can_teams", _CanTeams);
    model.Value("can_forces", _CanForces);
    model.Value("tech1_name", _Tech1Name);
    model.Value("tech2_name", _Tech2Name);
    model.Value("points1", _Points1);
    model.Value("points2", _Points2);
    model.Value("full1", _Full1);
    model.Value("full2", _Full2);
    const auto slotFields = [&model](const std::string& name, std::vector<MCSlot>& slots)
    {
        model.List(name, slots, std::pair{"open", &MCSlot::Open}, std::pair{"id", &MCSlot::Id},
                   std::pair{"number", &MCSlot::Number}, std::pair{"name", &MCSlot::Name},
                   std::pair{"colour", &MCSlot::Colour}, std::pair{"host", &MCSlot::Host}, std::pair{"me", &MCSlot::Me},
                   std::pair{"away", &MCSlot::Away}, std::pair{"note", &MCSlot::Note});
    };

    slotFields("slots1", _Slots1);
    slotFields("slots2", _Slots2);
    model.List("pool", _Pool, std::pair{"id", &MCCard::Id}, std::pair{"number", &MCCard::Number},
               std::pair{"name", &MCCard::Name}, std::pair{"colour", &MCCard::Colour}, std::pair{"host", &MCCard::Host},
               std::pair{"me", &MCCard::Me});
    model.List("waiting", _Waiting, std::pair{"name", &MCWaitingCard::Name}, std::pair{"mark", &MCWaitingCard::Mark},
               std::pair{"seat", &MCWaitingCard::Seat}, std::pair{"away", &MCWaitingCard::Away});
    model.Value("has_map", _HasMap);
    model.Value("can_campaign", _CanCampaign);
    model.Value("map_title", _MapTitle);
    model.Value("map_picture", _MapPicture);
    model.Value("map_time", _MapTime);
    MCBindDescription(model, "map_lines", _MapLines);
    model.Value("options_word", _OptionsWord);
    model.List("opts", _Opts, std::pair{"name", &MCOption::Name}, std::pair{"value", &MCOption::Value},
               std::pair{"off", &MCOption::Off});
    _Chat.Bind(model, "chat");
    model.Value("can_team_chat", _CanTeamChat);
    model.Value("update_line", _UpdateLine);
    model.Value("waits", _Waits);
    model.Value("wait_name", _WaitName);
    model.Value("wait_colour", _WaitColour);
    model.Value("wait_what", _WaitWhat);
    model.Value("mco_line", _McoLine);
    model.Value("start_word", _StartWord);
    model.Value("start_on", _StartOn);
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op campaign's room's parts.
    _Coop.Bind(model);

    if (DocumentPath() == MCRoomClassic::Document)
    {
        _Classic = _ParkedClassic != nullptr ? std::move(_ParkedClassic) : std::make_unique<MCRoomClassic>(*this);
        _Classic->Bind(model);
    }

    // A card's TEAM 1 and TEAM 2, and its drag onto a team's place or back to the players on no team.
    const auto argument = [](const Rml::VariantList& arguments, size_t at)
    { return arguments.size() > at ? arguments[at].Get<int>() : 0; };
    model.Event(
        "join", [this, argument](const Rml::VariantList& arguments)
        { PressJoin(static_cast<uint32_t>(argument(arguments, 0)), static_cast<int8_t>(argument(arguments, 1))); });
    model.Event("drag", [this, argument](const Rml::VariantList& arguments)
                { _Dragged = static_cast<uint32_t>(argument(arguments, 0)); });
    // Port-only (CLASSIC): CHOOSE CAMPAIGN's button there.
    model.Event("choose_campaign", [this](const Rml::VariantList&) { PressChooseCampaign(); });
    model.Event("drop",
                [this, argument](const Rml::VariantList& arguments)
                {
                    if (const std::optional<uint32_t> dragged = std::exchange(_Dragged, std::nullopt))
                    {
                        Drop(*dragged, static_cast<int8_t>(argument(arguments, 0)),
                             static_cast<int8_t>(argument(arguments, 1)));
                    }
                });
}

void MCRoomScreen::OnLoaded(Rml::ElementDocument& document)
{
    // Port-only (CLASSIC): its RP boxes and chat box; the rest are its model's events.
    if (_Classic != nullptr)
    {
        for (const int8_t team : {MCRoomModel::Team1, MCRoomModel::Team2})
        {
            OnText(MCRoomClassic::PointsId(static_cast<size_t>(team - MCRoomModel::Team1)),
                   [this, team](const std::string& typed, bool /*enter*/) { _Classic->TypedPoints(team, typed); });
        }

        _SayBox = document.GetElementById(SayId) != nullptr ? document.GetElementById(SayId)->GetObserverPtr()
                                                            : Rml::ObserverPtr<Rml::Element>();
        OnChatLine(SayId, [this](const std::string& line) { return SayTyped(line); });
        ListenForRemove();
        return;
    }

    const auto kept = [&document](const char* id)
    {
        Rml::Element* element = document.GetElementById(id);
        return element != nullptr ? element->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>();
    };

    for (size_t at = 0; at < _TechBoxes.size(); at++)
    {
        _TechBoxes[at] = kept(TechIds[at]);
        _PointsBoxes[at] = kept(PointsIds[at]);
    }

    _ToSwitch = kept(ToId);
    _SayBox = kept(SayId);

    // Port-only (Redux HD; you, 4 Dec: "when i click on rp ... it auto selects the entire thing so i can immediately begin
    // typing a new one"): a points box takes the focus with its number selected, from the keys at once and from a press
    // once its click is done; a later click in it puts the caret as usual.
    for (size_t at = 0; at < PointsIds.size(); at++)
    {
        const auto select = [](Rml::Event& event)
        {
            if (auto* box = dynamic_cast<Rml::ElementFormControlInput*>(event.GetCurrentElement()); box != nullptr)
            {
                box->Select();
            }
        };

        Listen(PointsIds[at], Rml::EventId::Focus,
               [this, at, select](Rml::Event& event)
               {
                   _PointsJustFocused = at;
                   select(event);
               });
        Listen(PointsIds[at], Rml::EventId::Click,
               [this, at, select](Rml::Event& event)
               {
                   if (_PointsJustFocused == at)
                   {
                       select(event);
                   }

                   _PointsJustFocused.reset();
               });
        Listen(PointsIds[at], Rml::EventId::Blur, [this](Rml::Event&) { _PointsJustFocused.reset(); });
    }

    OnClick("leave", [this] { PressLeave(); });
    // BEGIN PLANNING's button is LET IN while anyone waits on MCO: the same button, so the keys reach it the same way.
    OnClick("begin",
            [this]
            {
                if (_LetsIn)
                {
                    PressLetIn();
                    return;
                }

                PressBegin();
            });
    OnClick("choose-map", [this] { PressChooseMap(); });
    OnClick("change-map", [this] { PressChooseMap(); });
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN, and a co-op room's CHANGE.
    OnClick("choose-campaign", [this] { PressChooseCampaign(); });
    OnClick("change-campaign", [this] { PressChooseCampaign(); });
    // Port-only (the 0.8.6 trial's playtest): a co-op room's host's DIFFICULTY, Preferences' own, told to every game.
    OnChange(MCCoopRoomView::DifficultyId, [](int choice) { MCCoopSession::SetDifficulty(choice); });
    OnClick("view-options", [this] { PressOptions(); });
    OnClick("update", [this] { PressUpdate(); });
    ListenForRemove();
    TakeKeysFirst();

    for (const int8_t team : {MCRoomModel::Team1, MCRoomModel::Team2})
    {
        const size_t at = static_cast<size_t>(team - MCRoomModel::Team1);
        OnChange(TechIds[at], [this, team](int choice) { PickTechBase(team, TechBaseOf(choice)); });
        OnText(PointsIds[at], [this, team](const std::string& typed, bool /*enter*/) { TypePoints(team, typed); });
    }

    OnChatLine(SayId, [this](const std::string& line) { return SayTyped(line); });
}

void MCRoomScreen::ListenForRemove()
{
    // Port-only (Redux HD): the host's REMOVE on another player's card, by its right-click (Enter: OnKey).
    Listen(TeamsId, Rml::EventId::Mousedown,
           [this](Rml::Event& event)
           {
               if (event.GetParameter<int>("button", 0) != RightButton)
               {
                   return;
               }

               for (const Rml::Element* card = event.GetTargetElement(); card != nullptr; card = card->GetParentNode())
               {
                   if (card->IsClassSet(RemovableClass))
                   {
                       RemoveCard(*card);
                       return;
                   }
               }
           });
}

MCOptionalRef<Rml::Element> MCRoomScreen::FirstFocus(Rml::ElementDocument& document)
{
    // Port-only (CLASSIC): release 12's room gave no box the keys until one was clicked (so no caret blinks).
    if (DocumentPath() == MCRoomClassic::Document)
    {
        return std::nullopt;
    }

    // The chat's box: what a player in a room does most (the host's BEGIN PLANNING is a click or a Tab away).
    Rml::Element* say = document.GetElementById(SayId);
    return say != nullptr ? MCOptionalRef<Rml::Element>(*say) : std::nullopt;
}

void MCRoomScreen::OnShow()
{
    SDL_Log("Room: shown");
    MCTelemetry::OpeningScreenShown();
    MCRmlDialogs::SetPlace(Room().Name());
    _Dragged.reset();
    _ParkedClassic.reset();
    _StyleKept = {};
    _Chat.Forget();

    // The WIP 16 review: a line kept unsent (across UPDATE) keeps its TEAM too, while the player can still team-chat
    // (the update's check below sets ALL off a team); reset to ALL, Enter sent it to everyone.
    constexpr const char* BoxValue = "value";
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    const Rml::Element* say = document.has_value() ? document->get().GetElementById(SayId) : nullptr;
    const bool drafted = say != nullptr && !say->GetAttribute<Rml::String>(BoxValue, "").empty();

    if (Rml::Element* to = _ToSwitch.get(); to != nullptr && !drafted)
    {
        MCRmlKit::SetChoice(*to, AllChoice);
    }

    // Port-only (the WIP 14 review): CHOOSE MAP's maps looked at off the game's thread, ready as it opens.
    MCMatchMapCatalogue::Game().Look();
    ShowRoom();
    ShowControls();

    if (_Classic != nullptr && _Model != nullptr)
    {
        _Classic->OnShow();
        _Classic->Show(*_Model, ClassicFoot());
    }

    if (_Model != nullptr)
    {
        _Model->Changed();
    }
}

void MCRoomScreen::OnHide()
{
    SDL_Log("Room: hidden");
    _Dragged.reset();

    if (const std::shared_ptr<MCQuestionWindow> question = _Question.Lock(); question != nullptr)
    {
        question->Close();
    }

    CloseHostAsk();
}

void MCRoomScreen::OnDestroy()
{
    if (const std::shared_ptr<MCQuestionWindow> question = _Question.Lock(); question != nullptr)
    {
        question->Close();
    }

    CloseHostAsk();

    _Classic.reset();
    _ParkedClassic.reset();
    _Model.reset();
    MCRmlScreen::OnDestroy();
}

void MCRoomScreen::OnFrame()
{
    // The room's model goes with logistics.
    if (GlobalLog() == nullptr)
    {
        return;
    }

    Room().Tend();
    ShowRoom();
    ShowControls();
    ShowCardKeys();
    TendHostAsk();

    if (_Classic != nullptr && _Model != nullptr)
    {
        _Classic->Show(*_Model, ClassicFoot());
    }
}

MCRoomClassic::MCFoot MCRoomScreen::ClassicFoot() const
{
    // The update's line as release 12's room said it, in 1998's capitals, while nobody is waited for.
    const bool updateShows = GlobalLog() != nullptr && Room().StartWaits.empty() && MCLobbyUpdate::InRoom();
    // Port-only: whom or what the room waits for, the shared line's words in capitals: its own link to the room, the
    // players away, the map's hold, MCO's waiting players, or (a co-op room's guest's) the host.
    const std::string waits = !_Reconnecting.empty()       ? Capitals(_Reconnecting)
                              : !Room().StartWaits.empty() ? Room().StartWaits
                              : !_Waits.empty()            ? Capitals(_Waits)
                              : !_McoLine.empty()          ? Capitals(_McoLine)
                              : _Coop.Shown() && !_Hosting && !_WaitName.empty()
                                  ? Capitals(std::format(WaitingForFormat, _WaitName, _Coop.Model().WaitWhat()))
                                  : std::string();
    // Port fix: the foot draws the 1998 fonts' characters, and these lines are UTF-8 with names as typed: a name's ™
    // was its three UTF-8 bytes ("ACEâ„¢ IS WAITING...", the user's 21 Dec).
    return MCRoomClassic::MCFoot{.Hosting = _Hosting,
                                 .CanTeams = _CanTeams,
                                 .CanForces = _CanForces,
                                 .CanBegin = _LetsIn ? _CanLetIn : _CanBegin,
                                 .CanTeamChat = _CanTeamChat,
                                 .LetsIn = _LetsIn,
                                 .Waits = MCFontGlyphs::TextOf(waits),
                                 .Difficulty =
                                     _Coop.Shown() ? std::optional(Capitals(_Coop.Model().Difficulty())) : std::nullopt,
                                 .CanDifficulty = _Coop.Shown() && MCCoopSession::CanSetDifficulty(),
                                 .Update = updateShows ? UpdateLineText() : std::string()};
}

std::optional<MCRmlScreen::MCDrawnList> MCRoomScreen::DrawnListAt(Rml::Vector2i point)
{
    return _Classic != nullptr ? _Classic->ListAt(point) : std::nullopt;
}

bool MCRoomScreen::ScrollDrawnList(int which, float pixels)
{
    return _Classic != nullptr && _Classic->ScrollList(which, pixels);
}

bool MCRoomScreen::OnKey(int key, int /*modifiers*/)
{
    if (key != Rml::Input::KI_RETURN && key != Rml::Input::KI_NUMPADENTER)
    {
        return false;
    }

    const MCOptionalRef<const Rml::Element> card = CardWithKeys();

    if (!card.has_value())
    {
        return false;
    }

    RemoveCard(card->get());
    return true;
}

MCOptionalRef<const Rml::Element> MCRoomScreen::CardWithKeys() const
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    const Rml::Element* focused = document.has_value() && document->get().GetContext() != nullptr
                                      ? document->get().GetContext()->GetFocusElement()
                                      : nullptr;

    // Only the card itself: its TEAM 1 and TEAM 2 take their own Enter.
    return focused != nullptr && focused->IsClassSet(RemovableClass) ? MCOptionalRef<const Rml::Element>(*focused)
                                                                     : std::nullopt;
}

void MCRoomScreen::PressRemove(uint32_t playerId)
{
    const std::optional<std::string> name = OtherPlayerName(playerId);

    if (!name.has_value())
    {
        SDL_Log("Room: REMOVE on player %u, who has no other player's card here", playerId);
        return;
    }

    AskRemove(*name,
              [playerId, name = *name]
              {
                  if (!MCRemove::Player(playerId))
                  {
                      SDL_Log("Room: %s couldn't be removed (gone, or the room's battle begun)", name.c_str());
                  }
              });
}

void MCRoomScreen::PressRemoveWaiting(const std::string& name, const std::string& seat)
{
    // Port-only (Redux HD): by its seat when the card has one, so another waiting player of the name is let be.
    if (std::ranges::none_of(_Waiting, [&](const MCWaitingCard& card)
                             { return card.Name == name && (seat.empty() || card.Seat == seat); }))
    {
        SDL_Log("Room: REMOVE on %s, who isn't waiting here", name.c_str());
        return;
    }

    AskRemove(name,
              [name, seat]
              {
                  if (!MCRemove::Waiting(name, seat))
                  {
                      SDL_Log("Room: %s couldn't be removed (no longer in MCO's room)", name.c_str());
                  }
              });
}

void MCRoomScreen::AskRemove(std::string_view name, std::function<void()> remove)
{
    if (!_Hosting || _Question.Lock() != nullptr || _HostQuestion.Lock() != nullptr)
    {
        return;
    }

    SDL_Log("Room: REMOVE asked of %.*s", static_cast<int>(name.size()), name.data());
    _Question = MCQuestionWindow::Ask(*this, std::format(RemoveQuestionFormat, name, MCRemove::KeptOutFor.count()),
                                      std::string(RemoveWord), std::move(remove), {});
}

void MCRoomScreen::TendHostAsk()
{
    const std::optional<MCMcoHostAsk> ask = _Hosting ? MCMcoSeats::HostAsk() : std::nullopt;

    // The question goes by itself once MCO no longer names its request pending (its asker left, MCO's time ran out),
    // or the room no longer waits; asked again should the room wait again with it still pending.
    if (_HostQuestion.Lock() != nullptr && (!ask.has_value() || ask->Id != _HostAskShown))
    {
        SDL_Log("Room: the host request %s is no longer put to the host", _HostAskShown.c_str());
        CloseHostAsk();
    }

    if (!ask.has_value() || ask->Id == _HostAskShown || ask->Id == _HostAskAnswered || _Question.Lock() != nullptr)
    {
        return;
    }

    const std::string named = MCMcoApi::Printable(ask->Name);
    const std::string id = ask->Id;
    SDL_Log("Room: %s asks to host the room (request %s)", named.c_str(), id.c_str());
    _HostAskShown = id;
    _HostQuestion = MCQuestionWindow::AskEither(
        *this, std::format(HostAskFormat, named.empty() ? std::string(SomePlayer) : named), std::string(AcceptWord),
        [this, id] { AnswerHostAsk(id, true); }, std::string(DeclineWord), [this, id] { AnswerHostAsk(id, false); });
}

void MCRoomScreen::AnswerHostAsk(const std::string& id, bool accept)
{
    _HostAskAnswered = id;
    _HostAskShown.clear();
    MCMcoSeats::AnswerHostAsk(id, accept);
}

void MCRoomScreen::CloseHostAsk()
{
    if (const std::shared_ptr<MCQuestionWindow> question = _HostQuestion.Lock(); question != nullptr)
    {
        question->Close();
    }

    _HostAskShown.clear();
}

void MCRoomScreen::RemoveCard(const Rml::Element& card)
{
    if (const std::string name = card.GetAttribute<Rml::String>(RemoveNameAttribute, ""); !name.empty())
    {
        PressRemoveWaiting(name, card.GetAttribute<Rml::String>(RemoveSeatAttribute, ""));
        return;
    }

    if (const int playerId = card.GetAttribute<int>(RemoveAttribute, 0); playerId > 0)
    {
        PressRemove(static_cast<uint32_t>(playerId));
    }
}

std::optional<std::string> MCRoomScreen::OtherPlayerName(uint32_t playerId) const
{
    const auto other = [playerId](const auto& card)
    {
        if constexpr (requires { card.Open; })
        {
            if (card.Open)
            {
                return false;
            }
        }

        return !card.Me && std::cmp_equal(card.Id, playerId);
    };

    const auto in = [&other](const auto& cards) -> std::optional<std::string>
    {
        const auto found = std::ranges::find_if(cards, other);
        return found != cards.end() ? std::optional(found->Name) : std::nullopt;
    };

    if (std::optional<std::string> name = in(_Slots1))
    {
        return name;
    }

    if (std::optional<std::string> name = in(_Slots2))
    {
        return name;
    }

    return in(_Pool);
}

void MCRoomScreen::ShowCardKeys()
{
    const std::string_view enter = CardWithKeys().has_value() ? RemoveWord : SayWord;

    if (Keys.empty() || Keys.front().Does != enter)
    {
        Keys = {{std::string(EnterKey), std::string(enter)}, {std::string(EscapeKey), std::string(LeaveWord)}};
        ShowKeys();
    }
}

template <typename T> void MCRoomScreen::Keep(const char* name, T& value, T now)
{
    if (value == now)
    {
        return;
    }

    value = std::move(now);

    if (_Model != nullptr)
    {
        _Model->Changed(name);
    }
}

void MCRoomScreen::ShowRoom()
{
    if (GlobalLog() == nullptr)
    {
        return;
    }

    const MCRoomModel& room = Room();
    const MCRoomModel::MCWhere where = room.Where();
    const std::vector<MCRoomModel::MCPlayer> players = room.Players();
    const std::vector<MCMcoSeats::MCWaiting> waiting = room.Waiting();

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op campaign's room says so after where it is,
    // and on this network says nothing more.
    if (_Model != nullptr)
    {
        _Coop.Show(*_Model, Document());
    }

    const bool coop = _Coop.Shown();
    Keep("eyebrow", _Eyebrow, coop ? MCCoopRoomView::Eyebrow(RoomPlace()) : RoomPlace());
    Keep("name", _Name, room.Name());
    Keep("access", _Access,
         std::string(where == MCRoomModel::MCWhere::Internet       ? (room.Public() ? PublicAccess : PrivateAccess)
                     : where == MCRoomModel::MCWhere::Lan && !coop ? LanAccess
                                                                   : std::string_view()));
    Keep("code", _Code, where == MCRoomModel::MCWhere::Internet ? room.Code() : std::string());
    // MCO's waiting players are counted, as the host's door holds their places and INTERNET's list counts them.
    Keep("count", _Count, static_cast<int>(players.size() + waiting.size()));
    Keep("most", _Most, static_cast<int>(room.Most()));
    Keep("hosting", _Hosting, room.Hosting());
    Keep("can_teams", _CanTeams, room.CanChangeTeams());
    Keep("can_forces", _CanForces, room.CanChangeForces());
    ShowTeams(players, waiting);
    ShowMatch();
    ShowChat();
    ShowFoot(players, waiting);
}

void MCRoomScreen::ShowTeams(const std::vector<MCRoomModel::MCPlayer>& players,
                             const std::vector<MCMcoSeats::MCWaiting>& waiting)
{
    const MCRoomModel& room = Room();
    const auto techName = [&room](int8_t team)
    {
        const int8_t techBase = room.TechBase(team);
        return std::string(techBase == MCRoomModel::All    ? AllTechName
                           : techBase == MCRoomModel::Clan ? ClanName
                                                           : InnerSphereName);
    };

    Keep("tech1_name", _Tech1Name, techName(MCRoomModel::Team1));
    Keep("tech2_name", _Tech2Name, techName(MCRoomModel::Team2));

    // A box being typed in keeps what is typed (the host's), else the points as they stand.
    if (const MCOptionalRef<Rml::ElementDocument> document = Document(); document.has_value())
    {
        Rml::Element* focused =
            document->get().GetContext() != nullptr ? document->get().GetContext()->GetFocusElement() : nullptr;
        const auto typing = [this, focused](size_t at)
        { return focused != nullptr && focused == _PointsBoxes[at].get(); };

        if (!typing(0) || !_Hosting)
        {
            Keep("points1", _Points1, MCGroupedPoints(room.Points(MCRoomModel::Team1)));
        }

        if (!typing(1) || !_Hosting)
        {
            Keep("points2", _Points2, MCGroupedPoints(room.Points(MCRoomModel::Team2)));
        }
    }

    // Port-only (Redux HD): the places and cards built again only when the players or MCO's waiting ones change; port-only
    // (SPEC-rematch.md): or the match's players not in the room yet.
    std::vector<MCRoomEnd::MCAway> away = MCRoomEnd::AwayPlaces();

    if (_TeamsFrom.has_value() && std::get<0>(*_TeamsFrom) == players && std::get<1>(*_TeamsFrom) == waiting &&
        std::get<2>(*_TeamsFrom) == away)
    {
        return;
    }

    _TeamsFrom.emplace(players, waiting, away);
    _Built.Teams++;
    std::array<std::vector<MCSlot>, 2> slots;
    std::vector<MCCard> pool;

    for (std::vector<MCSlot>& team : slots)
    {
        team.resize(MCRoomModel::TeamSlots);
    }

    for (const MCRoomModel::MCPlayer& player : players)
    {
        const std::string colour = MCChatView::ColourOf(player.Number);
        const int number = static_cast<int>(&player - players.data()) + 1;

        if (player.Team == MCRoomModel::Team1 || player.Team == MCRoomModel::Team2)
        {
            std::vector<MCSlot>& team = slots[static_cast<size_t>(player.Team - MCRoomModel::Team1)];

            if (player.Slot >= 0 && static_cast<size_t>(player.Slot) < team.size())
            {
                team[static_cast<size_t>(player.Slot)] = MCSlot{.Open = false,
                                                                .Id = static_cast<int>(player.Id),
                                                                .Number = number,
                                                                .Name = player.Name,
                                                                .Colour = colour,
                                                                .Host = player.Host,
                                                                .Me = player.Me};
            }

            continue;
        }

        pool.push_back(MCCard{.Id = static_cast<int>(player.Id),
                              .Number = number,
                              .Name = player.Name,
                              .Colour = colour,
                              .Host = player.Host,
                              .Me = player.Me});
    }

    // Port-only (SPEC-rematch.md): the match's players not in the room yet, each in its place from the match while it's
    // open, else among the cards after the players on no team.
    std::vector<MCWaitingCard> cards;

    for (MCRoomEnd::MCAway& player : away)
    {
        if (player.Team == MCRoomModel::Team1 || player.Team == MCRoomModel::Team2)
        {
            std::vector<MCSlot>& team = slots[static_cast<size_t>(player.Team - MCRoomModel::Team1)];

            if (player.Slot >= 0 && static_cast<size_t>(player.Slot) < team.size() &&
                team[static_cast<size_t>(player.Slot)].Open)
            {
                team[static_cast<size_t>(player.Slot)] = MCSlot{.Open = false,
                                                                .Name = std::move(player.Name),
                                                                .Colour = std::move(player.Colour),
                                                                .Away = true,
                                                                .Note = std::move(player.Note)};
                continue;
            }
        }

        cards.push_back(MCWaitingCard{.Name = std::move(player.Name), .Mark = std::move(player.Note), .Away = true});
    }

    const auto full = [](const std::vector<MCSlot>& team) { return std::ranges::none_of(team, &MCSlot::Open); };
    Keep("full1", _Full1, full(slots[0]));
    Keep("full2", _Full2, full(slots[1]));
    Keep("slots1", _Slots1, std::move(slots[0]));
    Keep("slots2", _Slots2, std::move(slots[1]));
    Keep("pool", _Pool, std::move(pool));

    // MCO's waiting players after them: not players yet, so never placed.
    for (const MCMcoSeats::MCWaiting& player : waiting)
    {
        cards.push_back(MCWaitingCard{.Name = player.Name,
                                      .Mark = std::string(player.Ready ? WaitingMark : NotReadyMark),
                                      .Seat = player.ClientId});
    }

    Keep("waiting", _Waiting, std::move(cards));
}

void MCRoomScreen::ShowMatch()
{
    // The host's mission, or a guest's as its host named it (a guest has no file of the room's).
    const MCRoomModel& room = Room();
    const bool hasMap = room.HasMission();
    Keep("has_map", _HasMap, hasMap);
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN beside CHOOSE MAP for a room of two
    // or three, the host's; a launcher's while three or fewer are in it.
    Keep("can_campaign", _CanCampaign, MCChooseCampaignModel::Offered(room));
    // Its name as the menus show it (the packet's own, which the room sends, for a map not in the app's names).
    Keep("map_title", _MapTitle, hasMap ? MCMissionNames::Map(room.LoadedMission, room.MissionName) : std::string());
    const std::string_view mapFile = hasMap ? std::string_view(room.MapFile) : std::string_view();
    Keep("map_picture", _MapPicture, MCRmlArt::TerrainPicture(mapFile));
    Keep("map_time", _MapTime,
         hasMap && !room.MissionTime.empty() && room.MissionTime != NoTimeLimit
             ? std::format(TimeLimitFormat, room.MissionTime)
             : std::string());

    // The mission's description as one paragraph between 1998's banners, as the room's frames have it (CHOOSE MAP
    // shows its paragraphs); a new one from its top. Port-only (Redux HD): laid out again only when it changes.
    const std::vector<std::string> none;
    const std::vector<std::string>& described = hasMap ? room.Description : none;

    if (!_MapTextFrom.has_value() || *_MapTextFrom != described)
    {
        _MapTextFrom = described;
        _Built.MapText++;
        std::vector<MCDescriptionLine> lines =
            MCDescriptionLines(hasMap ? MCDescriptionRows(room.Description, true) : std::vector<MCDescriptionRow>{});

        if (lines != _MapLines)
        {
            MCDescriptionToTop(Document(), MapWordsId);
        }

        Keep("map_lines", _MapLines, std::move(lines));
    }

    Keep("options_word", _OptionsWord, std::string(room.CanChangeTeams() ? ChangeWord : ViewWord));

    // Port-only (Redux HD): the options read again only when what they're read from changes.
    std::vector<uint32_t> inputs = MatchOptionsKey();

    if (_OptionsFrom == inputs)
    {
        return;
    }

    _OptionsFrom = std::move(inputs);
    _Built.Options++;

    // The options as the match plays them (MATCH OPTIONS' rows), the most skilled pilot first as the room's frames
    // have it; the weapons as how many families are on. An option held (a player's game lacks it) shows grey.
    ReadMatchOptions();
    const std::span<const MCOptionRow> rows = MatchOptionRows();
    const std::string_view pilot = MCCapabilityOf(MCMatchOption::MostSkilledPilot).Name;
    std::vector<MCOption> options;
    int headings = 0;
    int weapons = 0;
    int weaponsOn = 0;
    int32_t weaponsRow = -1;

    for (size_t at = 0; at < rows.size(); ++at)
    {
        const MCOptionRow& row = rows[at];

        if (row.IsHeading())
        {
            headings++;

            if (headings > 1)
            {
                weaponsRow = static_cast<int32_t>(at);
            }

            continue;
        }

        if (headings > 1)
        {
            weapons++;
            weaponsOn += row.Value.has_value() && row.Value->get() != 0 ? 1 : 0;
            continue;
        }

        MCOption option{.Name = Sentence(row.Label),
                        .Value = ValueName(row),
                        .Off = !MatchOptionHeld(static_cast<int32_t>(at)).empty()};
        options.insert(row.Label == pilot ? options.begin() : options.end(), std::move(option));
    }

    if (weaponsRow >= 0)
    {
        options.push_back(MCOption{.Name = Sentence(rows[static_cast<size_t>(weaponsRow)].Label),
                                   .Value = weaponsOn == weapons ? std::format(AllWeaponsFormat, weapons)
                                                                 : std::format(SomeWeaponsFormat, weaponsOn, weapons),
                                   .Off = !MatchOptionHeld(weaponsRow).empty()});
    }

    Keep("opts", _Opts, std::move(options));
}

void MCRoomScreen::ShowChat()
{
    // Port-only (the WIP 14 and 15 reviews): a line typed and not sent stays in the room it was typed in (this screen is
    // kept for the whole run), whatever shows over the room meanwhile (UPDATE), until its match starts: the box empties
    // then, and in another room, so Enter can't send it to other players. Its TEAM goes with it, to other teammates. Port
    // fix (Redux HD): so does one typed for a team its player has left.
    const Rml::Element* say = _SayBox.get();
    const bool typed = say != nullptr && !say->GetAttribute<Rml::String>(ValueAttribute, "").empty();

    if (_Chat.NewMatch() || _Chat.TeamLeft(typed, ToTeam()))
    {
        EmptySay();
    }

    if (_Model != nullptr)
    {
        _Chat.Show(*_Model);
    }
}

bool MCRoomScreen::ToTeam() const
{
    if (_Classic != nullptr)
    {
        return _Classic->TeamChat();
    }

    Rml::Element* to = _ToSwitch.get();
    return to != nullptr && MCRmlKit::Choice(*to) == TeamChoice;
}

void MCRoomScreen::EmptySay()
{
    if (Rml::Element* say = _SayBox.get(); say != nullptr)
    {
        EmptyChatBox(*say);
    }

    if (Rml::Element* to = _ToSwitch.get(); to != nullptr)
    {
        MCRmlKit::SetChoice(*to, AllChoice);
    }

    if (_Classic != nullptr)
    {
        _Classic->SayToAll();
    }
}

void MCRoomScreen::ShowFoot(const std::vector<MCRoomModel::MCPlayer>& players,
                            const std::vector<MCMcoSeats::MCWaiting>& waiting)
{
    const MCRoomModel& room = Room();
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const auto me = std::ranges::find(players, true, &MCRoomModel::MCPlayer::Me);
    Keep("can_team_chat", _CanTeamChat, me != players.end() && me->Team != MCRoomModel::NoTeam);

    // Whom the start waits for (guests away updating), else the update waiting for a launcher's game.
    // Its names as typed ("Waiting for Ann to rejoin."), not the 1998 room's capitals. Port-only (Redux HD): with none
    // away, whom the map waits for ("Tell Ann to upgrade for this map's turrets.").
    // Port-only (Redux HD): before all of it, that this game's own link to the room is gone (MCRoomEnd::ReconnectingLine):
    // none of the rest can come about meanwhile.
    const std::string waitsLine = MCLobbyUpdate::StartWaitsLine();
    _Reconnecting = MCRoomEnd::ReconnectingLine();
    Keep("waits", _Waits,
         !_Reconnecting.empty()    ? _Reconnecting
         : room.StartWaits.empty() ? room.MapHeld
         : !waitsLine.empty()      ? waitsLine
                                   : Sentence(room.StartWaits));
    // Port-only (Redux HD): then MCO's waiting players, in the update's line's place and the guest's.
    Keep("mco_line", _McoLine, _Reconnecting.empty() && room.StartWaits.empty() ? McoLine(waiting) : std::string());
    // The update waiting, as a launcher's players start here: the HD art a program installed alone came for in the main
    // menu's foot's words, any other update in the update line's.
    const std::string artLine = DueArtLineText();
    Keep("update_line", _UpdateLine,
         !_Reconnecting.empty() || !room.StartWaits.empty() || !_McoLine.empty() || !MCLobbyUpdate::InRoom()
             ? std::string()
         : !artLine.empty() ? artLine
                            : Sentence(UpdateLineText()));

    // A guest waits for the host: to choose a map and the teams, or whichever is left, then to begin planning.
    const auto host = std::ranges::find(players, true, &MCRoomModel::MCPlayer::Host);
    const bool hasMap = room.HasMission();
    const bool placed = !players.empty() && std::ranges::all_of(players, [](const MCRoomModel::MCPlayer& player)
                                                                { return player.Team != MCRoomModel::NoTeam; });
    Keep("wait_name", _WaitName, host != players.end() && !room.Hosting() ? host->Name : std::string());
    Keep("wait_colour", _WaitColour, host != players.end() ? MCChatView::ColourOf(host->Number) : std::string());
    Keep("wait_what", _WaitWhat,
         std::string(hasMap && placed ? ToPlanning
                     : hasMap         ? ToChooseTeams
                     : placed         ? ToChooseMap
                                      : ToChoose));
    // The host's button: LET IN while anyone waits on MCO (on once every one is READY), else BEGIN PLANNING.
    const bool letsIn = room.LetsIn();
    _LetsIn = letsIn;
    _CanLetIn = room.CanLetIn();
    // Port-only (Redux HD): off while those let in are on their way (MCRoomModel::Admitting).
    _CanBegin = !letsIn && !room.Admitting() && room.Hosting() && room.CanStart && game != nullptr;
    Keep("start_word", _StartWord, std::string(letsIn ? LetInWord : BeginWord));
    Keep("start_on", _StartOn, letsIn ? _CanLetIn : _CanBegin);
}

std::string MCRoomScreen::McoLine(const std::vector<MCMcoSeats::MCWaiting>& waiting)
{
    if (waiting.empty())
    {
        return {};
    }

    const MCRoomModel& room = Room();
    const auto name = [](const MCMcoSeats::MCWaiting& player) { return player.Name; };
    const std::string everyone = MCNamedInSentence(waiting, [](const MCMcoSeats::MCWaiting&) { return true; }, name);

    if (room.LetInFailed())
    {
        return std::format(LetInFailedFormat, everyone);
    }

    if (room.LetsIn() && !room.CanLetIn())
    {
        return std::format(
            GetReadyFormat,
            MCNamedInSentence(waiting, [](const MCMcoSeats::MCWaiting& player) { return !player.Ready; }, name));
    }

    return std::vformat(waiting.size() == 1 ? OneWaitsFormat : SomeWaitFormat, std::make_format_args(everyone));
}

void MCRoomScreen::ShowControls()
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value() || GlobalLog() == nullptr)
    {
        return;
    }

    const MCRoomModel& room = Room();

    for (const int8_t team : {MCRoomModel::Team1, MCRoomModel::Team2})
    {
        const size_t at = static_cast<size_t>(team - MCRoomModel::Team1);

        if (Rml::Element* tech = _TechBoxes[at].get(); tech != nullptr)
        {
            const int choice = ChoiceOf(room.TechBase(team));

            if (MCRmlKit::Choice(*tech) != choice)
            {
                MCRmlKit::SetChoice(*tech, choice);
            }
        }

        Rml::Element* points = _PointsBoxes[at].get();
        const std::string& shown = at == 0 ? _Points1 : _Points2;
        Rml::Context* context = document->get().GetContext();

        if (points != nullptr && (context == nullptr || context->GetFocusElement() != points) &&
            points->GetAttribute<Rml::String>(ValueAttribute, "") != shown)
        {
            points->SetAttribute(ValueAttribute, shown);
        }
    }

    // Off a team the chat goes to all (its TEAM held): the switch says so, though it was on TEAM before.
    if (Rml::Element* to = _ToSwitch.get(); to != nullptr && !_CanTeamChat && MCRmlKit::Choice(*to) == TeamChoice)
    {
        MCRmlKit::SetChoice(*to, AllChoice);
    }
}

MCRoomScreen::MCSeen MCRoomScreen::Seen() const
{
    MCSeen seen{.Eyebrow = _Eyebrow,
                .Name = _Name,
                .Tech1 = _Tech1Name,
                .Tech2 = _Tech2Name,
                .Points1 = _Points1,
                .Points2 = _Points2,
                .Map = _HasMap ? _MapTitle : std::string(),
                .MapPicture = _HasMap && GlobalLog() != nullptr && !Room().MapFile.empty()
                                  ? std::format("{}{}", MCRmlArt::TerrainScheme, Room().MapFile)
                                  : std::string(),
                .MapTime = _HasMap ? _MapTime : std::string(),
                .UpdateLine = _UpdateLine,
                .Hosting = _Hosting,
                .Start = _Hosting ? _StartWord : std::string(),
                .CanBegin = _CanBegin,
                .CanLetIn = _LetsIn && _CanLetIn};
    std::vector<std::string> facts;

    if (!_Access.empty())
    {
        facts.push_back(_Access);
    }

    if (!_Code.empty())
    {
        facts.push_back(std::format("Code {}", _Code));
    }

    facts.push_back(std::format("{} of {} players", _Count, _Most));

    for (const std::string& fact : facts)
    {
        seen.Facts += seen.Facts.empty() ? fact : " | " + fact;
    }

    const auto places = [](const std::vector<MCSlot>& slots)
    {
        std::vector<std::string> shown;

        for (const MCSlot& slot : slots)
        {
            shown.push_back(slot.Open   ? std::string(OpenPlace)
                            : slot.Away ? std::format(WaitingSeenFormat, slot.Name, slot.Note)
                                        : slot.Name + std::string(slot.Host ? HostMark : std::string_view()));
        }

        return shown;
    };

    seen.Team1 = places(_Slots1);
    seen.Team2 = places(_Slots2);

    for (const MCCard& card : _Pool)
    {
        seen.Pool.push_back(card.Name);
    }

    for (const MCWaitingCard& card : _Waiting)
    {
        seen.Waiting.push_back(std::format(WaitingSeenFormat, card.Name, card.Mark));
    }

    seen.MapText = _MapLines;

    for (const MCOption& option : _Opts)
    {
        seen.Options.push_back(std::format("{} | {}", option.Name, option.Value));
    }

    for (const MCChatView::MCLine& line : _Chat.Lines())
    {
        seen.Chat.push_back(line.Game ? line.Text : std::format("{}: {}", line.Name, line.Text));
    }

    seen.Status = !_Waits.empty()                   ? _Waits
                  : !_McoLine.empty()               ? _McoLine
                  : !_UpdateLine.empty()            ? _UpdateLine
                  : !_Hosting && !_WaitName.empty() ? std::format("Waiting for {} {}", _WaitName, _WaitWhat)
                                                    : std::string();
    return seen;
}

void MCRoomScreen::PressBegin() const
{
    if (_CanBegin && GlobalLog() != nullptr)
    {
        Room().BeginPlanning();
    }
}

void MCRoomScreen::PressLetIn() const
{
    if (_LetsIn && _CanLetIn && GlobalLog() != nullptr)
    {
        SDL_Log("Room: LET IN");
        Room().LetIn();
    }
}

void MCRoomScreen::PressLeave()
{
    if (Back)
    {
        Back();
    }
}

void MCRoomScreen::PressJoin(uint32_t playerId, int8_t team)
{
    Room().JoinTeam(playerId, team);
}

void MCRoomScreen::Drop(uint32_t playerId, int8_t team, int8_t slot)
{
    MCRoomModel& room = Room();

    if (team != MCRoomModel::Team1 && team != MCRoomModel::Team2)
    {
        room.Assign(playerId, MCRoomModel::NoTeam, 0);
        return;
    }

    // A place taken: the card goes to the team's first open one, as TEAM 1 and TEAM 2 send it.
    const std::array<uint32_t, MCRoomModel::TeamSlots>& placed =
        team == MCRoomModel::Team1 ? room.Team1Players : room.Team2Players;

    // Port-only (SPEC-rematch.md): a place a match's player not in the room yet is shown in counts as taken.
    const std::vector<MCSlot>& shown = team == MCRoomModel::Team1 ? _Slots1 : _Slots2;
    const bool held = slot >= 0 && static_cast<size_t>(slot) < shown.size() && shown[static_cast<size_t>(slot)].Away;

    if (slot >= 0 && static_cast<size_t>(slot) < placed.size() &&
        placed[static_cast<size_t>(slot)] == MCRoomModel::NoPlayer && !held)
    {
        room.Assign(playerId, team, slot);
        return;
    }

    room.JoinTeam(playerId, team);
}

void MCRoomScreen::TypePoints(int8_t team, std::string_view typed)
{
    if (const std::optional<int32_t> points = Ungrouped(typed); points.has_value())
    {
        Room().SetPoints(team, *points);
    }
}

void MCRoomScreen::PickTechBase(int8_t team, int8_t techBase)
{
    Room().SetTechBase(team, techBase);
    // The switch follows the model (back where it was when the host can't change it now).
    ShowControls();
}

bool MCRoomScreen::SayTyped(const std::string& line)
{
    if (!MCChatView::CanSay())
    {
        return false;
    }

    // Its player may have left the team it's for since the last frame.
    if (_Chat.TeamLeft(!line.empty(), ToTeam()))
    {
        EmptySay();
        return true;
    }

    Say(line, ToTeam());
    return true;
}

void MCRoomScreen::Say(std::string_view text, bool toTeam)
{
    const std::optional<MCChatView::MCSaid> said = MCChatView::Say(text, toTeam);

    // Port-only (Redux HD; SPEC-mco-hosting.md's "The chat"): only the ready room's line to all is said in its MCO room
    // too, from this game's seat there, as the session got it. A team's line, and every other screen's (the briefing's,
    // the campaign's), stay in the session.
    if (said.has_value() && !said->ToTeam)
    {
        MCMcoSeats::PlayerSaid(said->Text);
    }
}

void MCRoomScreen::PressChooseMap()
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): never in a co-op room, whose CHANGE picks another
    // co-op campaign: back to a match is leaving and hosting again.
    if (!Room().CanChangeTeams() || _Coop.Shown())
    {
        return;
    }

    // CHOOSE MAP's window, the room's map picked; its CHOOSE loads the map into the room (1998's LOAD MAP).
    ShowChooseMapWindow(Room().LoadedMission,
                        [](const std::string& file)
                        {
                            if (GlobalLog() != nullptr)
                            {
                                GlobalLog()->Room.ChooseMission(file);
                            }
                        });
}

void MCRoomScreen::PressChooseCampaign()
{
    const MCRoomModel& room = Room();
    const bool changing = _Coop.Shown() && _Coop.Model().CanChange();

    if (!changing && !MCChooseCampaignModel::Offered(room))
    {
        SDL_Log("Room: CHOOSE CAMPAIGN isn't offered here (%d players, %s)", room.Most(),
                room.HasMission() ? "a map or campaign chosen" : "not the host's");
        return;
    }

    // Its window, the co-op room's campaign picked (CHANGE's); its CHOOSE hosts the one picked in the room, or the room
    // says why not, naming it.
    ShowChooseCampaignWindow(changing ? MCChooseCampaignModel::RoomsChoice() : std::nullopt,
                             [](const MCCoopChoice& choice)
                             {
                                 if (GlobalLog() == nullptr || MCChooseCampaignModel::Host(choice))
                                 {
                                     return;
                                 }

                                 MCRmlDialogs::Show(
                                     MCRmlDialog::MCSay{.Eyebrow = GlobalLog()->Room.Name(),
                                                        .Text = MCChooseCampaignModel::NotHostedText(choice),
                                                        .Main = std::string(OkWord),
                                                        .UntilAnswered = true});
                             });
}

void MCRoomScreen::PressOptions()
{
    // A co-op campaign plays by none of them.
    if (PlaysCoopCampaign())
    {
        return;
    }

    ShowMatchOptionsWindow();
}

void MCRoomScreen::PressUpdate()
{
    // Stage 6's UPDATE through the screens' flow over the room (BACK brings the room back as it stands).
    MCUpdateScreen::Open();
}

// ---- in the 1998 room's place ----

namespace
{
    MCGuiHandle<MCRoomScreen>& Made()
    {
        static MCGuiHandle<MCRoomScreen> made;
        return made;
    }
}

void ShowRoomScreen()
{
    // Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the room in the style INTERFACE STYLE picks as it opens; one
    // made in the other style is made again.
    if (const std::shared_ptr<MCRoomScreen> made = Made().Lock();
        made != nullptr && !made->Shown() && made->DocumentPath() != DocumentNow())
    {
        made->Close();
    }

    MCRmlFlow::Needed(Made(), "the room").Show();
}

void HideRoomScreen()
{
    // MATCH OPTIONS' and CHOOSE MAP's windows go with the room they are over.
    if (MatchOptionsWindowShown())
    {
        MatchOptionsWindow()->Hide();
    }

    if (ChooseMapWindowShown())
    {
        ChooseMapWindow()->Hide();
    }

    // Port-only (Redux HD): and CHOOSE CAMPAIGN's.
    if (ChooseCampaignWindowShown())
    {
        ChooseCampaignWindow()->Hide();
    }

    if (Made() && Made()->Shown())
    {
        Made()->Hide();
    }
}

std::string RoomPlace()
{
    const MCRoomModel::MCWhere where =
        GlobalLog() != nullptr ? GlobalLog()->Room.Where() : MCRoomModel::MCWhere::Launcher;
    return std::string(where == MCRoomModel::MCWhere::Internet ? InternetPlace
                       : where == MCRoomModel::MCWhere::Lan    ? LanPlace
                                                               : LauncherPlace);
}

MCGuiHandle<MCRoomScreen> RoomScreen()
{
    return Made();
}

bool RoomScreenShown()
{
    return Made() && Made()->Shown();
}

bool RoomScreenOnTop()
{
    if (!RoomScreenShown())
    {
        return false;
    }

    const MCOptionalRef<MCRmlScreen> top = Made()->Layer().Top();
    return top.has_value() && Made().Is(top->get());
}

// ---- a launcher's way in ----

namespace
{
    constexpr const char* LauncherDocument = "launcher.rml";
    /// <summary>The room a bare <c>-join</c> joins, while its name isn't known.</summary>
    constexpr std::string_view SomeGame = "the game";
    constexpr std::string_view CancelWord = "Cancel";

    MCGuiHandle<MCLauncherScreen>& Launcher()
    {
        static MCGuiHandle<MCLauncherScreen> made;
        return made;
    }

    [[noreturn]] void EndTheGame()
    {
        KillTheGame();
    }
}

MCLauncherScreen::MCLauncherScreen()
{
    SetDocument(LauncherDocument);
    Keys = {{"ESC", "Cancel"}};
    Back = [] { EndTheGame(); };
}

std::string MCLauncherScreen::JoinLine()
{
    if (LobbyLaunchArgs.IsHost)
    {
        return std::string(MCGameJoin::HostingText);
    }

    // The launcher's -session names it; a bare -join learns it once the session is found.
    std::string name = LobbyLaunchArgs.SessionName;

    if (name.empty() && GlobalLog() != nullptr)
    {
        name = GlobalLog()->Room.Name();
    }

    return std::format(MCGameJoin::JoiningFormat, name.empty() ? SomeGame : std::string_view(name));
}

void MCLauncherScreen::OnShow()
{
    SDL_Log("Launcher: joining shown");
    _Said.clear();

    // A say the change of screens hid (the host's update wait, "Bob closed the game.") comes back over the painting
    // (MCRmlDialogs::Tend) in place of the join's.
    if (!MCRmlDialogs::Returning())
    {
        Say();
    }
}

void MCLauncherScreen::OnFrame()
{
    const MCGuiHandle<MCRmlDialog> dialog = MCRmlDialogs::Dialog();

    if (!dialog || MCRmlDialogs::Returning())
    {
        return;
    }

    // Before the game's first room, the join's dialog says what the link's wait would ("Connecting...") and stays up
    // through the link's own: its line again when the room's name is found, or when that wait ended it.
    const bool roomSeen = static_cast<bool>(RoomScreen());

    if (!MCRmlDialogs::Shown())
    {
        if (!roomSeen)
        {
            Say();
        }

        return;
    }

    const MCRmlDialog::MCSay& said = dialog->Said();
    const bool wait = said.Main.empty() && said.Other.empty();

    if (wait && !roomSeen)
    {
        Say();
        return;
    }

    // A later wait (the host restarting into an update) with the join's way out: CANCEL ends the game, as the 1998
    // waiting screen's button did. It stays a wait, which ends as it would have.
    if (wait)
    {
        MCRmlDialog::MCSay cancellable = said;
        cancellable.Other = std::string(CancelWord);
        cancellable.OnOther = [] { EndTheGame(); };
        cancellable.Wait = true;
        MCRmlDialogs::Show(std::move(cancellable));
        return;
    }

    // Its own join's line, once the room's name is found.
    if (!_Said.empty() && said.Heading == _Said && JoinLine() != _Said)
    {
        Say();
    }
}

void MCLauncherScreen::Say()
{
    _Said = JoinLine();
    MCRmlDialogs::Show(MCRmlDialog::MCSay{.Eyebrow = std::string(LauncherPlace),
                                          .Heading = _Said,
                                          .Main = {},
                                          .Other = std::string(CancelWord),
                                          .OnOther = [] { EndTheGame(); }});
}

void ShowLauncherScreen()
{
    MCRmlFlow::Needed(Launcher(), "the launcher's join").Show();
}

bool LauncherScreenShown()
{
    return Launcher() && Launcher()->Shown();
}
