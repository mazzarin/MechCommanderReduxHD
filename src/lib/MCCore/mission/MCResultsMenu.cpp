#include "stdafx.h"
#include "mission/MCResultsMenu.h"
#include "iface/MCBattleModel.h"
#include "iface/MCFriendlyMechIcon.h"
#include "iface/MCMechIcon.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCResultsClassic.h"
#include "mission/MCResultsReads.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRoomEnd.h"
#include "network/MCRematch.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCTeam.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/SystemInterface.h>

namespace
{
    constexpr const char* ScreenDocument = "results.rml";
    constexpr const char* ScreenModel = "results";
    /// <summary>The document's buttons (ui/results.rml).</summary>
    constexpr const char* MoveOnId = "move-on";
    constexpr const char* RematchId = "rematch";
    constexpr std::string_view EnterKey = "Enter";
    constexpr const char* ButtonClass = "button";
    /// <summary>Port-only (SPEC-rematch.md): the choices line's word classes, and a name's colour not among the places.</summary>
    constexpr std::string_view ChoiceWordClass = "state";
    constexpr std::string_view ChoiceRematchClass = "state cream";
    constexpr std::string_view ChoiceColour = "cream";
    constexpr const char* RetryId = "retry";
    /// <summary>A match's switch over the pilots' boxes: whose side; its keys (MCRmlLayer: a screen's list switch).</summary>
    constexpr const char* PagesId = "pages";
    constexpr std::string_view PagesKeys = "Z C";
    constexpr std::string_view PagesKeysDo = "Change side";
    /// <summary>Port-only (the 0.8.6 trial's playtest): a co-op mission's switch, over each player's MechWarriors.</summary>
    constexpr std::string_view PlayerPagesKeysDo = "Change player";
    /// <summary>The switch's hint: a match's, a co-op mission's.</summary>
    constexpr std::string_view PagesHint = "Whose side";
    constexpr std::string_view PlayerPagesHint = "Whose MechWarriors";
    /// <summary>Port-only (the 0.8.6 trial's playtest): a co-op guest's line once its NEXT MISSION is pressed.</summary>
    constexpr std::string_view WaitingFormat = "Waiting for {}.";
    /// <summary>The pilots' boxes, two columns of six (1998's): a page's cards.</summary>
    constexpr size_t PilotBoxes = 12;
    /// <summary>A side's page past its first twelve pilots: the side and the pilots' places ("Friendly 13-24").</summary>
    constexpr std::string_view PageFormat = "{} {}";
    constexpr std::string_view PlacesFormat = "{}-{}";

    /// <summary>The game's words: buffer, the warriors' ranks, an empty salvage, the best pilot's side.</summary>
    constexpr int StringBuffer = 0xfe;
    constexpr uint32_t RankStrings = 0x70;
    constexpr int32_t HighestRank = 3;
    constexpr uint32_t NoSalvageString = 0x361;
    constexpr uint32_t FriendlyString = 0xb6;
    constexpr uint32_t EnemyString = 0xb7;

    /// <summary>Warrior status of a dead pilot; the wounds past which 1998's results call a pilot injured.</summary>
    constexpr int32_t PilotDead = 4;
    constexpr float WoundedPast = 4.0f;
    /// <summary>A pilot's health in pips (six wounds is death).</summary>
    constexpr float HealthPips = 6.0f;
    constexpr float WholePercent = 100.0f;
    constexpr double MsASecond = 1000.0;

    /// <summary>The objectives' marks.</summary>
    constexpr std::string_view DoneState = "done";
    constexpr std::string_view FailedState = "failed";
    constexpr std::string_view OpenState = "open";

    /// <summary>
    /// Port-only (SPEC-menus.md's INTERFACE STYLE): the results' document: release 12's (MCResultsClassic) under CLASSIC,
    /// the remade one under MODERN.
    /// </summary>
    const char* DocumentNow()
    {
        return MCMenusStyle::Classic() ? MCResultsClassic::Document : ScreenDocument;
    }

    MCGuiHandle<MCResultsScreen>& TheScreen()
    {
        static MCGuiHandle<MCResultsScreen> screen;
        return screen;
    }

    /// <summary>The pictures read ahead for the results (MCResultsMenu::ReadPicturesAhead), until they close.</summary>
    std::shared_ptr<MCRmlArt::MCPicturesAhead>& EndPictures()
    {
        static std::shared_ptr<MCRmlArt::MCPicturesAhead> pictures;
        return pictures;
    }

    /// <summary>
    /// The next briefing's map read ahead from the results (MCResultsMenu::ReadMapAhead), until the next mission's
    /// interface starts: the briefing shows it the frame logistics starts.
    /// </summary>
    std::shared_ptr<MCRmlArt::MCPicturesAhead>& NextMap()
    {
        static std::shared_ptr<MCRmlArt::MCPicturesAhead> map;
        return map;
    }

    /// <summary>
    /// The results' own pictures (results.rml's, as RmlUi names them): the objectives' marks, done and failed; the cross
    /// over a lost 'Mech and a killed pilot's skull; the surfaces of their cards, wells and buttons.
    /// </summary>
    constexpr std::array<std::string_view, 7> OwnPictures = {
        "art/tick.png",           "art/cross.png",        "art/lost.png",           "art/killed.png",
        "art/loadout/raised.png", "art/loadout/sunk.png", "art/loadout/button.png",
    };

    /// <summary>The mission's eyebrow, read as its load starts (MCResultsMenu::BeforeMission).</summary>
    std::string& MissionEyebrow()
    {
        static std::string eyebrow;
        return eyebrow;
    }

    double RmlNow()
    {
        Rml::SystemInterface* system = Rml::GetSystemInterface();
        return system != nullptr ? system->GetElapsedTime() : 0.0;
    }

    std::string GameWord(uint32_t id)
    {
        return LoadGameString(id, StringBuffer);
    }

    std::string Points(int32_t points)
    {
        return std::format(MCResultsMenu::PointsFormat, MCGroupedPoints(points));
    }

    std::string Tons(float tons)
    {
        return std::format(MCResultsMenu::TonsFormat, std::lround(tons));
    }

    /// <summary>A skill's place on its meter, a percentage of the skills' range (1998's bar: 55 pixels across it).</summary>
    float SkillPercent(int32_t skill)
    {
        const float range = MaxPilotSkill - MinPilotSkill;
        return range > 0.0f
                   ? std::clamp((static_cast<float>(skill) - MinPilotSkill) / range * WholePercent, 0.0f, WholePercent)
                   : 0.0f;
    }

    /// <summary>The mover <paramref name="warrior"/> drove, if it's still there.</summary>
    std::shared_ptr<MCMover> MoverOf(const MCMechWarrior& warrior)
    {
        const std::shared_ptr<MCGameObject> vehicle = LockObject(warrior.Vehicle);
        return vehicle != nullptr && IsMoverClass(vehicle->ObjectClass) ? std::static_pointer_cast<MCMover>(vehicle)
                                                                        : nullptr;
    }

    /// <summary>A 'Mech's outline, whole, as the store draws it (none for another mover).</summary>
    std::string WholeOutline(const MCMover& mover)
    {
        if (mover.ObjectClass != MCObjectClass::BattleMech)
        {
            return std::string(MCCampaignScreen::NoPicture);
        }

        const auto& mech = static_cast<const MCBattleMech&>(mover);
        return MCCampaignMenu::Pictured(MCRmlArt::WholeUnitSource(true, mech.NameIndex));
    }

    /// <summary>
    /// The picture of a unit's outline as the battle left it, a 'Mech's or a vehicle's, each location in its damage's
    /// colour as the battle's own diagram had it (none for another mover).
    /// </summary>
    std::string BattleOutline(const MCMover& mover)
    {
        const bool mech = mover.ObjectClass == MCObjectClass::BattleMech;

        if (!mech && mover.ObjectClass != MCObjectClass::GroundVehicle)
        {
            return {};
        }

        std::vector<std::optional<int32_t>> states(
            static_cast<size_t>(mech ? MCRmlArt::MechOutlineLocations : MCRmlArt::VehicleOutlineLocations));

        for (size_t location = 0; location < states.size(); ++location)
        {
            const auto at = static_cast<int32_t>(location);

            // A vehicle's location without armour is none, as the store's outline of it (MCLogistics::VehicleBodyLocState).
            if (mech ||
                (at < mover.NumBodyLocations() && at < mover.NumArmorLocations() && mover.Armor[location].MaxArmor > 0))
            {
                states[location] = MCMechIcon::LocationState(mover, at);
            }
        }

        const int32_t nameIndex = mech ? static_cast<const MCBattleMech&>(mover).NameIndex
                                       : static_cast<const MCGroundVehicle&>(mover).NameIndex;
        return MCRmlArt::UnitSource(mech, nameIndex, states);
    }

    /// <summary>A pilot's health in pips.</summary>
    int Health(const MCMechWarrior& warrior)
    {
        return static_cast<int>(std::clamp(std::round(HealthPips - warrior.Wounds), 0.0f, HealthPips));
    }

    /// <summary>
    /// <paramref name="mover"/>'s condition, 0 to 1, as the battle's bar showed it (its armour, weapons and pilot): none
    /// left for one lost or without its pilot.
    /// </summary>
    float Condition(MCMover& mover)
    {
        const float condition =
            mover.IsDisabled() != 0 || mover.GetPilot() == nullptr ? 0.0f : mover.GetTotalEffectiveness();
        // Not a number for a 'Mech made without weapons.
        return condition > 0.0f ? std::min(condition, 1.0f) : 0.0f;
    }

    /// <summary>
    /// <paramref name="warrior"/>'s card: with <paramref name="before"/>, as the mission found them (a campaign's or solo
    /// mission's: each skill's gain and a promotion), else as they stand (a match's, which changes no pilot).
    /// </summary>
    MCResultsScreen::MCPilotCard PilotCard(const MCMechWarrior& warrior,
                                           MCOptionalRef<const MCMissionPilotResult> before = std::nullopt)
    {
        const std::shared_ptr<MCMover> mover = MoverOf(warrior);
        const int32_t rank = static_cast<int8_t>(warrior.Rank);
        const bool dead = warrior.Status == PilotDead;
        const bool wounded = warrior.Wounds > WoundedPast;
        const float condition = mover != nullptr ? Condition(*mover) : 0.0f;
        const bool vehicle = mover != nullptr && mover->ObjectClass == MCObjectClass::GroundVehicle;
        const std::string outline = mover != nullptr ? BattleOutline(*mover) : std::string();
        const std::string face = MCCampaignMenu::PilotSource(warrior.Picture);
        const std::shared_ptr<MCFriendlyMechIcon> icon = MCResultsReads::Card(warrior);
        MCResultsScreen::MCPilotCard card{
            .Outline = MCCampaignMenu::Pictured(outline),
            .Face = MCCampaignMenu::Pictured(face),
            .Condition = static_cast<int>(std::lround(condition * WholePercent)),
            .Shade = MCCampaignMenu::ConditionShade(condition),
            .Health = dead ? 0 : Health(warrior),
            .Lost = mover != nullptr && mover->IsDisabled() != 0,
            // A vehicle's crew's card names the vehicle, as the battle's own card does (MCFriendlyMechIcon::DrawIcon):
            // every match vehicle's crew is CREW.
            .Name = vehicle ? std::string(mover->GetIfaceName()) : warrior.Callsign,
            .Vehicle = vehicle,
            .Status = std::string(dead      ? MCResultsMenu::KilledWord
                                  : wounded ? MCResultsMenu::WoundedWord
                                            : MCResultsMenu::ActiveWord),
            .StatusColour = dead      ? "red"
                            : wounded ? "orange"
                                      : "white",
            .Kills = std::to_string(MCMissionEnd::Kills(warrior)),
            .Rank =
                rank >= 0 && rank <= HighestRank ? GameWord(RankStrings + static_cast<uint32_t>(rank)) : std::string(),
            .Promoted = before.has_value() && before->get().OldRank < rank,
            .Gone = dead,
            .OutlineSource = outline,
            .FaceSource = face,
            .Effect = condition,
            .Wounds = warrior.Wounds,
            .State = dead      ? MCResultsScreen::MCPilotState::Killed
                     : wounded ? MCResultsScreen::MCPilotState::Wounded
                               : MCResultsScreen::MCPilotState::Active,
            .Lance = icon != nullptr ? std::optional(icon->Unit->Lance) : std::nullopt};

        for (size_t at = 0; at < ResultsSkillOrder.size(); ++at)
        {
            const int32_t skill = ResultsSkillOrder[at];
            const auto now = static_cast<int32_t>(warrior.SkillRank[skill]);
            const int32_t was = before.has_value() ? before->get().Skills[static_cast<size_t>(skill)] : now;
            card.Skills.push_back(
                MCResultsScreen::MCSkill{.Name = std::string(MCResultsMenu::SkillNames[at]),
                                         .Value = std::to_string(now),
                                         .Gain = now > was ? std::format("+{}", now - was) : std::string(),
                                         .Fill = SkillPercent(was),
                                         .Gained = std::max(SkillPercent(now) - SkillPercent(was), 0.0f),
                                         .Was = was,
                                         .Now = now});
        }

        return card;
    }
}

MCResultsScreen::MCResultsScreen()
{
    SetDocument(DocumentNow());
    // Escape skips the count, as 1998's did (Enter and Space too: OnKey); the results' only ways on are their buttons.
    Back = [this] { Skip(); };
    // A match's best pilot's pictures, bound in single player too (an empty decorator is no picture's syntax error).
    _BestMech = MCCampaignScreen::NoPicture;
    _BestFace = MCCampaignScreen::NoPicture;
}

MCResultsScreen::~MCResultsScreen() = default;

void MCResultsScreen::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, ScreenModel);
    MCRmlModel& model = *_Model;
    model.Value("match", _MatchBoxes);
    model.Value("pagesSwitched", _PagesSwitched);
    model.Value("pagesHint", _PagesHint);
    model.Value("eyebrow", _Eyebrow);
    _Pips.Bind(model);
    model.Value("title", _Title);
    model.Value("earned", _Earned);
    model.Value("moveOn", _MoveOn);
    model.Value("rematch", _RematchShown);
    model.Value("rematchLeads", _RematchLeads);
    model.Value("rematchWord", _RematchWord);
    model.Value("rematchChosen", _RematchChosen);
    model.Value("choicesShown", _ChoicesShown);
    model.Value("choicesSaid", _ChoicesSaid);
    model.List("choices", _Choices, std::pair{"name", &MCChoiceRow::Name}, std::pair{"colour", &MCChoiceRow::Colour},
               std::pair{"word", &MCChoiceRow::Word}, std::pair{"wordClass", &MCChoiceRow::WordClass});
    model.Value("retry", _RetryShown);
    model.Value("retryWord", _RetryWord);
    model.Value("time", _MatchTime);
    model.Value("salvageShown", _SalvageShown);
    model.Value("noSalvage", _NoSalvage);
    model.Value("noSalvageText", _NoSalvageText);
    model.List("figures", _Figures, std::pair{"n", &MCFigure::Number}, std::pair{"what", &MCFigure::What},
               std::pair{"shown", &MCFigure::Shown});
    model.List("objectives", _Objectives, std::pair{"name", &MCObjectiveRow::Name},
               std::pair{"points", &MCObjectiveRow::Points}, std::pair{"state", &MCObjectiveRow::State},
               std::pair{"head", &MCObjectiveRow::Head}, std::pair{"shown", &MCObjectiveRow::Shown});
    model.List("salvage", _Salvage, std::pair{"head", &MCSalvageRow::Head},
               std::pair{"picture", &MCSalvageRow::Picture}, std::pair{"name", &MCSalvageRow::Name},
               std::pair{"note", &MCSalvageRow::Note});
    // The skills' list first: the pilots' rows hold their skills (RmlUi's register then knows a list of skills).
    model.List("skillTypes", _NoSkills, std::pair{"name", &MCSkill::Name}, std::pair{"value", &MCSkill::Value},
               std::pair{"gain", &MCSkill::Gain}, std::pair{"fill", &MCSkill::Fill},
               std::pair{"gained", &MCSkill::Gained});
    // The cards' type, then the pages that hold them (it stays empty, as the skills' list).
    model.List("pilotTypes", _NoPilots, std::pair{"outline", &MCPilotCard::Outline},
               std::pair{"condition", &MCPilotCard::Condition}, std::pair{"shade", &MCPilotCard::Shade},
               std::pair{"health", &MCPilotCard::Health}, std::pair{"lost", &MCPilotCard::Lost},
               std::pair{"face", &MCPilotCard::Face}, std::pair{"name", &MCPilotCard::Name},
               std::pair{"nameColour", &MCPilotCard::NameColour}, std::pair{"vehicle", &MCPilotCard::Vehicle},
               std::pair{"status", &MCPilotCard::Status}, std::pair{"statusColour", &MCPilotCard::StatusColour},
               std::pair{"kills", &MCPilotCard::Kills}, std::pair{"rank", &MCPilotCard::Rank},
               std::pair{"promoted", &MCPilotCard::Promoted}, std::pair{"gone", &MCPilotCard::Gone},
               std::pair{"shown", &MCPilotCard::Shown}, std::pair{"skills", &MCPilotCard::Skills});
    model.List("places", _Places, std::pair{"at", &MCPlaceRow::At}, std::pair{"name", &MCPlaceRow::Name},
               std::pair{"colour", &MCPlaceRow::Colour}, std::pair{"side", &MCPlaceRow::Side},
               std::pair{"kills", &MCPlaceRow::Kills});
    model.List("pages", _Pages, std::pair{"name", &MCPilotPage::Name}, std::pair{"cards", &MCPilotPage::Cards});
    model.Value("pageShown", _PageShown);
    model.Value("best", _Best);
    model.Value("bestWho", _BestWho);
    model.Value("bestWhat", _BestWhat);
    model.Value("bestTons", _BestTons);
    model.Value("bestMech", _BestMech);
    model.Value("bestFace", _BestFace);
    model.Value("bestHealth", _BestHealth);
    model.Value("bestKills", _BestKills);
    model.Value("bestSide", _BestSide);
    model.Value("bestCommander", _BestCommander);
    model.Value("bestColour", _BestColour);

    if (DocumentPath() == MCResultsClassic::Document)
    {
        _Classic = _ParkedClassic != nullptr ? std::move(_ParkedClassic) : std::make_unique<MCResultsClassic>(*this);
        _Classic->Bind(model);
    }
}

std::string MCResultsScreen::StyleDocument() const
{
    return DocumentNow();
}

void MCResultsScreen::OnStyleLeft()
{
    if (_Classic != nullptr)
    {
        _Classic->Unbind();
        _ParkedClassic = std::move(_Classic);
    }

    _Model.reset();
}

void MCResultsScreen::OnStyleTaken(bool shown)
{
    if (!shown)
    {
        Tell();
    }
}

MCOptionalRef<Rml::Element> MCResultsScreen::FirstFocus(Rml::ElementDocument& document)
{
    // Port-only (CLASSIC): release 12's results lit no button before the mouse; Enter still presses the main way on (OnKey).
    if (_Classic != nullptr)
    {
        return std::nullopt;
    }

    return _RematchLeads ? ElementById(RematchId) : MCRmlScreen::FirstFocus(document);
}

void MCResultsScreen::ShowRematch(bool shown)
{
    _RematchShown = shown;
    const bool led = std::exchange(_RematchLeads, shown && _Coop);
    const auto enter = std::ranges::find(Keys, EnterKey, &MCRmlKeyHint::Key);

    if (enter != Keys.end())
    {
        enter->Does = _RematchLeads ? _RematchWord : _MoveOn;
    }

    if (!led || _RematchLeads || !Shown())
    {
        return;
    }

    // It led and is gone (a guest's host left): Enter is DONE's now, and the keys' focus with it.
    ShowKeys();
    const MCOptionalRef<Rml::Element> rematch = ElementById(RematchId);
    const MCOptionalRef<Rml::Element> moveOn = ElementById(MoveOnId);

    if (rematch.has_value() && moveOn.has_value() && Layer().Context().GetFocusElement() == &rematch->get())
    {
        moveOn->get().Focus(true);
    }
}

std::optional<MCRmlScreen::MCDrawnList> MCResultsScreen::DrawnListAt(Rml::Vector2i point)
{
    return _Classic != nullptr ? _Classic->ListAt(point) : std::nullopt;
}

bool MCResultsScreen::ScrollDrawnList(int /*which*/, float pixels)
{
    return _Classic != nullptr && _Classic->ScrollList(pixels);
}

void MCResultsScreen::Tell()
{
    if (_Model == nullptr)
    {
        return;
    }

    if (_Classic != nullptr)
    {
        _Classic->Show();
    }
    else
    {
        _Model->Changed();
    }
}

auto MCResultsScreen::Best() const -> MCOptionalRef<const MCBestPilot>
{
    return _BestPilot.has_value() ? MCOptionalRef<const MCBestPilot>(*_BestPilot) : std::nullopt;
}

MCOptionalRef<MCResultsClassic> MCResultsScreen::Classic() const
{
    return MCOptionalOf(_Classic.get());
}

void MCResultsScreen::OnLoaded(Rml::ElementDocument& /*document*/)
{
    OnClick(MoveOnId, [this] { MoveOn(); });
    OnClick(RematchId, [this] { Rematch(); });
    OnClick(RetryId, [this] { Retry(); });
    OnChange(PagesId, [this](int at) { ShowPage(static_cast<size_t>(std::max(at, 0))); });
    // Before RmlUi's own presses: NEXT MISSION has the focus from the first frame.
    TakeKeysFirst();
}

void MCResultsScreen::OnDestroy()
{
    if (_Begun)
    {
        MCMissionEnd::End();
    }

    _Classic.reset();
    _ParkedClassic.reset();
    _Model.reset();
    MCRmlScreen::OnDestroy();
}

void MCResultsScreen::SetUp(MCMissionResults results)
{
    _Match = MultiPlayer() != nullptr;
    _MatchBoxes = !MCMissionEnd::CampaignResults();
    _Coop = _Match && !_MatchBoxes;
    _Begun = true;
    _Count.Start();
    _Results = std::move(results);
    _Lost = MCMissionEnd::Lost();
    _Title = _Lost ? MCResultsMenu::LostTitle : MCResultsMenu::WonTitle;
    _Eyebrow = MissionEyebrow();
    // Port-only (SPEC-menus.md's RETRY): beside the way back to the briefing, a loss's quick way back into the same
    // mission; the two named by what they do with the force (Redux HD 0.9.1).
    _RetryShown = !_Match && Mission()->CanRetry();
    _RetryWord = MCResultsMenu::RetryWord;
    _MoveOn = _Match        ? MCResultsMenu::DoneWord
              : _RetryShown ? MCResultsMenu::ChangeForceWord
              : _Lost       ? MCResultsMenu::ReplayMissionWord
                            : MCResultsMenu::NextMissionWord;
    _RematchWord = !MCRoomEnd::PlayedCoop() ? MCResultsMenu::RematchWord
                   : _Lost                  ? MCResultsMenu::ReplayMissionWord
                                            : MCResultsMenu::NextMissionWord;
    Keys = {{std::string(EnterKey), _MoveOn}};
    _Figures.clear();

    const std::array<int32_t, MCResultsMenu::FigureNames.size()> values = _Results.Statistics.Values();

    for (size_t at = 0; at < MCResultsMenu::FigureNames.size(); ++at)
    {
        _Figures.push_back(
            MCFigure{.Number = std::to_string(values[at]), .What = std::string(MCResultsMenu::FigureNames[at])});
    }

    // Co-op's rows are the campaign's, as single player's.
    if (_MatchBoxes)
    {
        FillMatch();
    }
    else
    {
        FillSinglePlayer();
    }

    // A match's switch over the boxes (a co-op mission's over its players'), from the keys too.
    _PagesSwitched = _Pages.size() > 1;
    _PagesHint = _Coop ? PlayerPagesHint : PagesHint;

    if (_PagesSwitched)
    {
        Keys.push_back(
            MCRmlKeyHint{.Key = std::string(PagesKeys), .Does = std::string(_Coop ? PlayerPagesKeysDo : PagesKeysDo)});
    }

    ShowRematch(_Match && (MCRoomEnd::OffersRematchAll() || MCRoomEnd::OffersRematch() || MCRoomEnd::WaitsForHost()));
    _RematchChosen = false;
    _ChoicesSeen.reset();
    ShowChoices();
    _ClosesAt = MCMissionEnd::TimesOut()
                    ? std::optional<double>(RmlNow() + static_cast<double>(MCMissionEnd::MatchTimeout) / MsASecond)
                    : std::nullopt;
    ShowCounted();
    Tell();
}

namespace
{
    /// <summary>
    /// <paramref name="objective"/>'s row; none for one neither done, failed nor open, which isn't listed.
    /// </summary>
    std::optional<MCResultsScreen::MCObjectiveRow> ObjectiveRow(const MCScenarioObjective& objective)
    {
        using MCState = MCResultsScreen::MCObjectiveState;

        struct MCMark
        {
            std::string_view State;
            MCState Reached = MCState::Open;
        };

        std::optional<MCMark> mark;

        switch (objective.Status)
        {
            case MCScenarioObjective::Succeeded:
                mark = MCMark{DoneState, MCState::Done};
                break;
            case MCScenarioObjective::Failed:
                mark = MCMark{FailedState, MCState::Failed};
                break;
            case MCScenarioObjective::Pending:
                mark = MCMark{OpenState, MCState::Open};
                break;
            default:
                return std::nullopt;
        }

        return MCResultsScreen::MCObjectiveRow{.Name = objective.Name,
                                               .Points =
                                                   objective.Points != 0 ? Points(objective.Points) : std::string(),
                                               .State = std::string(mark->State),
                                               .Reached = mark->Reached,
                                               .Worth = objective.Points};
    }
}

void MCResultsScreen::FillSinglePlayer()
{
    _Earned = MCMissionEnd::CountsResourcePoints() ? MCGroupedPoints(0) : std::string();
    _EarnedPoints.reset();
    _BestPilot.reset();
    const MCObjectiveList& objectives = Scenario()->Objectives;
    _Objectives.clear();
    _ObjectiveSteps.clear();
    bool secondaryHead = false;

    // As the 1998 screen lists them: each step's objectives of its type, 0 .. count, the tonnage bonus after the
    // secondary ones; an objective neither done, failed nor open isn't listed.
    for (const MCResultsStep step : {MCResultsStep::PrimaryObjectives, MCResultsStep::SecondaryObjectives})
    {
        const uint32_t wantedType =
            step != MCResultsStep::PrimaryObjectives ? MCScenarioObjective::Secondary : MCScenarioObjective::Primary;

        for (int32_t index = 0; index <= objectives.Count(); index++)
        {
            std::optional<MCObjectiveRow> row =
                objectives[index].Type == wantedType ? ObjectiveRow(objectives[index]) : std::nullopt;

            if (row.has_value())
            {
                if (wantedType == MCScenarioObjective::Secondary && !secondaryHead)
                {
                    row->Head = MCResultsMenu::SecondaryHead;
                    row->Group = MCObjectiveGroup::Secondary;
                    secondaryHead = true;
                }

                _Objectives.push_back(std::move(*row));
                _ObjectiveSteps.emplace_back(step, index);
            }

            if (index == objectives.Count() && step == MCResultsStep::SecondaryObjectives &&
                MCMissionEnd::ShowsTonnageBonus())
            {
                const MCScenarioObjective& bonus = objectives[objectives.Count()];
                _Objectives.push_back(MCObjectiveRow{.Name = bonus.Name,
                                                     .Points = Points(bonus.Points),
                                                     .State = std::string(DoneState),
                                                     .Head = std::string(MCResultsMenu::BonusHead),
                                                     .Reached = MCObjectiveState::Done,
                                                     .Group = MCObjectiveGroup::Bonus,
                                                     .Worth = bonus.Points});
                _ObjectiveSteps.emplace_back(step, index);
            }
        }
    }

    _NoSalvageText = MCRmlDialogs::SentenceCase(GameWord(NoSalvageString)) + ".";
    _Salvage.clear();
    _Wrecks.clear();

    if (_Coop)
    {
        FillCoopSalvage();
    }
    else
    {
        FillSalvage();
    }

    const auto cardsOf = [this](const std::vector<MCMissionPilotResult>& results)
    {
        std::vector<MCPilotCard> cards;

        for (const MCMissionPilotResult& result : results)
        {
            const std::shared_ptr<MCMechWarrior> warrior = result.Warrior.lock();
            cards.push_back(warrior != nullptr ? PilotCard(*warrior, result) : MCPilotCard());
        }

        return cards;
    };

    _PageShown = 0;

    // Port-only (the 0.8.6 trial's playtest): a co-op mission's every player's MechWarriors, a page each under the
    // player's name, this game's own first (counted up as single player's; the others' shown with them at the end).
    if (_Coop && !_Results.PilotGroups.empty())
    {
        _Pages.clear();

        for (const MCMissionPilotGroup& group : _Results.PilotGroups)
        {
            _Pages.push_back(MCPilotPage{.Name = group.Name, .Cards = cardsOf(group.Pilots)});
        }

        return;
    }

    // Every pilot who dropped on the one page, twelve at most (MCDeploy's slots).
    _Pages = {MCPilotPage{.Cards = cardsOf(_Results.Pilots)}};
}

namespace
{
    /// <summary>A 'Mech salvaged, as the salvage list shows it.</summary>
    MCResultsScreen::MCSalvageRow SalvagedMech(MCMover& mech)
    {
        return {.Picture = WholeOutline(mech),
                .Name = std::string(mech.GetIfaceName()),
                .Note = Tons(mech.TonnageClass),
                .Mech = true};
    }

    /// <summary>How many of component <paramref name="id"/> were salvaged.</summary>
    MCResultsScreen::MCSalvageRow SalvagedPart(uint8_t id, int32_t count)
    {
        return {.Picture = std::string(MCCampaignScreen::NoPicture),
                .Name = MasterComponentList[id].Name,
                .Note = std::format(MCResultsMenu::SalvagedFormat, count)};
    }
}

void MCResultsScreen::FillSalvage()
{
    // What the campaign gets (the bridge: the 'Mechs salvaged, and the parts from what was salvaged, each part summed).
    std::vector<std::pair<uint8_t, int32_t>> parts;

    for (const std::shared_ptr<MCGameObject>& object : MCResultsReads::Salvage())
    {
        std::ranges::copy(MCSalvageLines::Of(*object), std::back_inserter(_Wrecks));

        if (object->ObjectClass == MCObjectClass::BattleMech)
        {
            _Salvage.push_back(SalvagedMech(static_cast<MCMover&>(*object)));
        }

        for (const MCSalvageItem& item : object->GetSalvage())
        {
            const auto part = std::ranges::find(parts, item.ItemId, &std::pair<uint8_t, int32_t>::first);

            if (part != parts.end())
            {
                part->second += item.NumItems;
            }
            else
            {
                parts.emplace_back(item.ItemId, item.NumItems);
            }
        }
    }

    for (const auto& [id, count] : parts)
    {
        _Salvage.push_back(SalvagedPart(id, count));
    }
}

void MCResultsScreen::FillCoopSalvage()
{
    // Dealt among the players by the host's game (MCCoopSession::Gather), which tells the others with the campaign's
    // save; a mission lost gives none.
    const std::optional<std::vector<MCCoopSpoilsOf>> spoils = MCCoopSession::Spoils();
    _SalvageKnown = spoils.has_value() || MCMissionEnd::Lost();

    for (const MCCoopSpoilsOf& player : spoils.value_or(std::vector<MCCoopSpoilsOf>()))
    {
        const size_t first = _Salvage.size();
        const size_t firstLine = _Wrecks.size();

        // The 'Mechs first, as single player's list has them.
        for (const MCCoopSpoil& thing : player.Things)
        {
            if (const auto mech = thing.Unit != 0
                                      ? std::dynamic_pointer_cast<MCMover>(ObjectList()->FindObjectFromPart(thing.Unit))
                                      : nullptr;
                mech != nullptr)
            {
                _Salvage.push_back(SalvagedMech(*mech));
                std::ranges::copy(MCSalvageLines::Of(*mech), std::back_inserter(_Wrecks));
            }
        }

        // In 1998's list the loose parts come first, under the player's name: dealt one by one, they are no wreck's.
        std::vector<MCSalvageLines::MCLine> loose{{.Kind = MCSalvageLines::MCKind::Player, .Text = player.Name}};

        for (const MCCoopSpoil& thing : player.Things)
        {
            if (thing.Unit == 0)
            {
                _Salvage.push_back(SalvagedPart(thing.MasterId, thing.Count));
                loose.push_back(MCSalvageLines::Part(thing.MasterId, thing.Count));
            }
        }

        if (loose.size() > 1)
        {
            loose.push_back({});
        }

        if (first < _Salvage.size())
        {
            _Salvage[first].Head = player.Name;
            _Wrecks.insert(_Wrecks.begin() + static_cast<std::ptrdiff_t>(firstLine), loose.begin(), loose.end());
        }
    }
}

void MCResultsScreen::FillMatch()
{
    _Earned.clear();
    _EarnedPoints.reset();
    _Objectives.clear();
    _ObjectiveSteps.clear();
    _Salvage.clear();
    _Wrecks.clear();
    _MatchTime = MCMissionEnd::MatchTime();
    const std::shared_ptr<MCTeam> home = HomeTeam();

    // The player's team's primary objectives, as release 12's results listed them, without RP.
    if (home != nullptr)
    {
        const MCObjectiveList& objectives = Scenario()->Objectives;
        const int32_t end =
            std::min(home->FirstObjective + static_cast<int32_t>(home->NumObjectives), objectives.Count());

        for (int32_t index = std::max(home->FirstObjective, 0); index < end; index++)
        {
            if (std::optional<MCObjectiveRow> row = objectives[index].Type == MCScenarioObjective::Primary
                                                        ? ObjectiveRow(objectives[index])
                                                        : std::nullopt;
                row.has_value())
            {
                row->Points.clear();
                row->Worth = 0;
                row->Shown = true;
                _Objectives.push_back(std::move(*row));
            }
        }
    }

    const std::vector<MCCommanderLine>& commanders = _Results.CommanderLines;
    const auto commander = [&commanders](int32_t number) -> MCOptionalRef<const MCCommanderLine>
    {
        const auto found = std::ranges::find(commanders, number, &MCCommanderLine::Number);
        return found != commanders.end() ? MCOptionalRef<const MCCommanderLine>(*found) : std::nullopt;
    };

    _Places.clear();

    for (const MCCommanderLine& line : commanders)
    {
        // Port-only (Redux HD): the map's third side's line says what it lost where a team's says its team.
        const std::string side = line.Losses.has_value() ? std::format(MCResultsMenu::LostFormat, *line.Losses)
                                 : line.Team > 0         ? std::format(MCResultsMenu::TeamFormat, line.Team)
                                                         : std::string();
        _Places.push_back(MCPlaceRow{.At = std::format("{}.", line.Place),
                                     .Name = line.Name,
                                     .Colour = MCChatView::ColourOf(line.Number),
                                     .Side = side,
                                     .Kills = std::to_string(line.Score)});
    }

    // The best pilot: the pilots' first, by kills (1998's). Port fix as the 1998 screen's: none when there's none.
    const std::shared_ptr<MCMechWarrior> warrior =
        _Results.Pilots.empty() ? nullptr : _Results.Pilots.front().Warrior.lock();
    const std::shared_ptr<MCMover> mover = warrior != nullptr ? MoverOf(*warrior) : nullptr;
    _Best = mover != nullptr;
    _BestPilot.reset();

    if (_Best)
    {
        const MCOptionalRef<const MCCommanderLine> who = commander(mover->GetCommanderId());
        const int32_t kills = _Results.Pilots.front().OldRank;
        MCPilotCard card = PilotCard(*warrior);
        _BestWho = warrior->Callsign;
        _BestWhat = mover->GetIfaceName();
        _BestTons = Tons(mover->TonnageClass);
        _BestMech = card.Outline;
        _BestFace = card.Face;
        _BestHealth = Health(*warrior);
        _BestKills = kills == 1 ? std::string(MCResultsMenu::OneKill) : std::format(MCResultsMenu::KillsFormat, kills);
        _BestSide = GameWord(home != nullptr && warrior->Alignment == home->Alignment ? FriendlyString : EnemyString);
        _BestCommander = who.has_value() ? who->get().Name : std::string();
        _BestColour = who.has_value() ? MCChatView::ColourOf(who->get().Number) : std::string();
        _BestPilot =
            MCBestPilot{.Card = std::move(card), .Commander = _BestCommander, .Side = _BestSide, .Kills = kills};
    }

    // The pilots by side (1998's FRIENDLY UNIT STATISTICS and ENEMY UNIT STATISTICS), each by kills, the results'
    // order; the third side's have none (a map's computer units have no pilots' rows, MCMissionResults).
    std::vector<MCPilotCard> friendly;
    std::vector<MCPilotCard> enemy;

    for (const MCMissionPilotResult& result : _Results.Pilots)
    {
        if (const std::shared_ptr<MCMechWarrior> pilot = result.Warrior.lock(); pilot != nullptr)
        {
            const bool ours = home != nullptr && pilot->Alignment == home->Alignment;
            MCPilotCard card = PilotCard(*pilot);

            // Whose unit: its name in its commander's colour, as the commanders' list and the chat name them.
            if (const std::shared_ptr<MCMover> unit = MoverOf(*pilot); unit != nullptr)
            {
                if (const MCOptionalRef<const MCCommanderLine> who = commander(unit->GetCommanderId()); who.has_value())
                {
                    card.NameColour = MCChatView::ColourOf(who->get().Number);
                    card.Commander = who->get().Name;
                }
            }

            (ours ? friendly : enemy).push_back(std::move(card));
        }
    }

    // The player's side first shown (1998's), every card at once (its match screen drew them whole).
    _Pages.clear();
    _PageShown = 0;
    AddPages(GameWord(FriendlyString), std::move(friendly));
    AddPages(GameWord(EnemyString), std::move(enemy));

    // The battle's numbers at once (1998's match screen drew them whole).
    for (MCFigure& figure : _Figures)
    {
        figure.Shown = true;
    }
}

void MCResultsScreen::AddPages(const std::string& side, std::vector<MCPilotCard> cards)
{
    for (MCPilotCard& card : cards)
    {
        card.Shown = true;
    }

    // A side's twelve boxes at a time: past twelve, each page named by its pilots' places; a side without pilots still
    // has its page (1998's switch always had both).
    const size_t pages = std::max<size_t>((cards.size() + PilotBoxes - 1) / PilotBoxes, 1);

    for (size_t page = 0; page < pages; ++page)
    {
        const size_t first = page * PilotBoxes;
        const size_t last = std::min(first + PilotBoxes, cards.size());
        const std::string places = std::format(PlacesFormat, first + 1, last);
        _Pages.push_back(MCPilotPage{
            .Name = pages == 1 ? side : std::format(PageFormat, side, places),
            .Places = page == 0 ? std::string() : places,
            .Cards = std::vector<MCPilotCard>(cards.begin() + static_cast<std::ptrdiff_t>(std::min(first, last)),
                                              cards.begin() + static_cast<std::ptrdiff_t>(last))});
    }
}

auto MCResultsScreen::Pilots() const -> const std::vector<MCPilotCard>&
{
    static const std::vector<MCPilotCard> none;
    return PageShown() < _Pages.size() ? _Pages[PageShown()].Cards : none;
}

void MCResultsScreen::ShowPage(size_t at)
{
    if (at >= _Pages.size() || at == PageShown())
    {
        return;
    }

    _PageShown = static_cast<int>(at);
    Tell();
}

bool MCResultsScreen::ShowCounted()
{
    if (_MatchBoxes)
    {
        return false;
    }

    bool changed = false;
    const auto set = [&changed](auto& value, auto now)
    {
        if (value != now)
        {
            value = std::move(now);
            changed = true;
        }
    };

    if (MCMissionEnd::CountsResourcePoints())
    {
        const int32_t points = _Count.ShownResourcePoints();
        set(_Earned, MCGroupedPoints(std::max(points, 0)));
        set(_EarnedPoints, points >= 0 ? std::optional(points) : std::nullopt);
    }

    const int32_t statistics = _Count.StatisticsShown();

    for (size_t at = 0; at < _Figures.size(); ++at)
    {
        set(_Figures[at].Shown, static_cast<int32_t>(at) < statistics);
    }

    for (size_t at = 0; at < _Objectives.size(); ++at)
    {
        set(_Objectives[at].Shown, _Count.ObjectiveShown(_ObjectiveSteps[at].first, _ObjectiveSteps[at].second));
    }

    // The pilots' boxes in their order (a mission's one page; a match's are shown whole, AddPages).
    size_t cards = 0;

    for (const MCPilotPage& page : _Pages)
    {
        cards += page.Cards.size();
    }

    const int32_t pilots = _Count.PilotsShown(cards);
    int32_t at = 0;

    for (MCPilotPage& page : _Pages)
    {
        for (MCPilotCard& card : page.Cards)
        {
            set(card.Shown, at < pilots);
            ++at;
        }
    }

    // The salvage with the debriefing, as 1998's text box came up.
    set(_NoSalvage, _Count.Finished() && _Salvage.empty() && _SalvageKnown);
    set(_SalvageShown, _Count.Finished());
    return changed;
}

void MCResultsScreen::OnFrame()
{
    if (!_Begun)
    {
        return;
    }

    if (_Classic != nullptr)
    {
        _Classic->OnFrame();
    }
    else if (_Model != nullptr)
    {
        _Pips.Take(*_Model, Layer().Unit());
    }

    if (!_MatchBoxes)
    {
        _Count.Run(_Results);
    }

    const bool choices = _Match && ShowChoices();

    // A co-op guest whose host's word of the salvage came after its results (its save asked for again).
    const bool salvage = _Coop && !_SalvageKnown && MCCoopSession::Spoils().has_value();

    if (salvage)
    {
        FillCoopSalvage();
    }

    if (ShowCounted() || choices || salvage)
    {
        Tell();
    }

    if (_MoveOnBy.has_value())
    {
        MoveOn();
    }

    // A launcher's match: its results close by themselves (1998's 90 seconds), as a press of DONE.
    if (_ClosesAt.has_value() && RmlNow() >= *_ClosesAt)
    {
        _ClosesAt.reset();
        SDL_Log("Results: a launcher's match's results close after %u s", MCMissionEnd::MatchTimeout / 1000);
        Mission()->LeaveResults();
    }
}

auto MCResultsScreen::ChoicesText() const -> std::string
{
    if (!_ChoicesShown)
    {
        return {};
    }

    std::string text;

    for (const MCChoiceRow& row : _Choices)
    {
        text += (text.empty() ? "" : ", ") + row.Name + (row.Word.empty() ? "" : " " + row.Word);
    }

    return _ChoicesSaid.empty() ? text : text + " | " + _ChoicesSaid;
}

auto MCResultsScreen::ShowChoices() -> bool
{
    const uint32_t changes = MCRematch::Changes();
    // Port-only (the 0.8.6 trial's playtest): a co-op guest's NEXT MISSION pressed, whom it waits for; before either,
    // that this game's own link to the room is gone (MCRoomEnd::ReconnectingLine).
    const bool waits = MCRoomEnd::WaitsForHost();
    const std::string reconnecting = MCRoomEnd::ReconnectingLine();
    const std::string said = !reconnecting.empty()     ? reconnecting
                             : _RematchChosen && waits ? std::format(WaitingFormat, MCRoomEnd::WaitedHostName())
                                                       : MCRoomEnd::ResultsLine();
    const bool offered = MCRoomEnd::OffersRematchAll() || waits;

    if (_ChoicesSeen == changes && said == _ChoicesSaid && offered == _OfferedSeen)
    {
        return false;
    }

    _ChoicesSeen = changes;
    _OfferedSeen = offered;
    _ChoicesSaid = said;
    _Choices.clear();
    bool chosen = false;

    // The others, in the match's order, each in its colour as the commanders' places have it.
    for (const MCRematch::MCPlayer& player : MCRematch::Players())
    {
        if (player.Me)
        {
            continue;
        }

        // Its own: another player may have its name.
        const bool placed = std::ranges::contains(_Places, player.Name, &MCPlaceRow::Name);
        const std::string_view word = MCRematch::WordOf(player.Choice);
        chosen = chosen || player.Choice != MCRematch::MCChoice::None;
        _Choices.push_back(MCChoiceRow{.Name = player.Name,
                                       .Colour = placed ? player.Colour : std::string(ChoiceColour),
                                       .Word = std::string(word),
                                       .WordClass = player.Choice == MCRematch::MCChoice::Rematch
                                                        ? std::string(ChoiceRematchClass)
                                                        : std::string(ChoiceWordClass),
                                       .Rematch = player.Choice == MCRematch::MCChoice::Rematch});
    }

    // Hidden until someone has chosen, or the line says why REMATCH went.
    _ChoicesShown = chosen || !said.empty();

    // REMATCH goes with the rematch started without this game (or the room's next session gone); a co-op guest's NEXT
    // MISSION with its host.
    if (_RematchShown && !offered && !MCRoomEnd::OffersRematch())
    {
        ShowRematch(false);
        _RematchChosen = false;
    }

    return true;
}

void MCResultsScreen::Skip()
{
    _Count.Skip();
}

bool MCResultsScreen::OnKey(int key, int /*modifiers*/)
{
    const bool presses =
        key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER || key == Rml::Input::KI_SPACE;

    const bool along = key == Rml::Input::KI_LEFT || key == Rml::Input::KI_RIGHT || key == Rml::Input::KI_TAB;

    if (_Classic != nullptr && (presses ? Finished() && TakeMainWay(true)
                                : along ? TakeMainWay(false)
                                        : _Classic->OnKey(key)))
    {
        return true;
    }

    if (!presses || Finished())
    {
        return false;
    }

    Skip();
    return true;
}

bool MCResultsScreen::TakeMainWay(bool press)
{
    if (const Rml::Element* focus = Layer().Context().GetFocusElement();
        focus != nullptr && focus->IsClassSet(ButtonClass))
    {
        return false;
    }

    const MCOptionalRef<Rml::Element> main = ElementById(_RematchLeads ? RematchId : MoveOnId);

    if (!main.has_value())
    {
        return false;
    }

    if (press)
    {
        main->get().Click();
    }
    else
    {
        main->get().Focus(true);
    }

    return true;
}

void MCResultsScreen::MoveOn()
{
    // Port fix (Redux HD): DONE counts from its press, before the wait below: the host's NEXT MISSION heard meanwhile took
    // the player along.
    if (_Match && !MCRoomEnd::Rematching())
    {
        MCRoomEnd::DonePressed();
    }

    // Port-only (Redux HD): a co-op guest with the win, once the host's save has brought it (a moment after the results).
    if (_Match && MCCoopSession::AwaitsWin())
    {
        constexpr double MostWaitSeconds = 3.0;
        _MoveOnBy = _MoveOnBy.value_or(RmlNow() + MostWaitSeconds);

        if (RmlNow() < *_MoveOnBy)
        {
            return;
        }
    }

    _MoveOnBy.reset();

    // Port-only (Redux HD): a rematch under way closes them itself (network/MCRoomEnd.h).
    // Port-only (SPEC-rematch.md): DONE told to everyone first, where every player chooses; a host's waits for its
    // step to the room's next session, which then closes the results to hand the room on.
    if (!MCRoomEnd::Rematching() && (!_Match || MCRoomEnd::Done()))
    {
        Mission()->LeaveResults();
    }
}

void MCResultsScreen::Rematch()
{
    if (!_RematchShown || _RematchChosen)
    {
        return;
    }

    // Port-only (the 0.8.6 trial's playtest): a co-op guest's NEXT MISSION waits for its host's, which takes it on.
    if (MCRoomEnd::WaitsForHost())
    {
        _RematchChosen = true;
        SDL_Log("Results: NEXT MISSION, waiting for the host's");

        ShowChoices();
        Tell();
        return;
    }

    // Port-only (Redux HD; SPEC-rematch.md): REMATCH for every player stays, off, until the results close into the room.
    if (MCRoomEnd::OffersRematchAll())
    {
        _RematchChosen = true;
        MCRoomEnd::Rematch();
        Tell();
        return;
    }

    ShowRematch(false);
    Tell();
    MCRoomEnd::Rematch();
}

void MCResultsScreen::Retry() const
{
    if (_RetryShown)
    {
        Mission()->Retry();
    }
}

bool MCResultsScreen::Finished() const
{
    return _MatchBoxes || _Count.Finished();
}

// MCResultsMenu

void MCResultsMenu::BeforeMission()
{
    std::string& eyebrow = MissionEyebrow();
    eyebrow.clear();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        return;
    }

    const MCCampaignMenu::MCMissionRead mission = MCCampaignMenu::ReadMission();

    // A match: its room (LAN, Internet, a launcher's) and the room's name, then the mission's; a campaign's mission
    // (co-op's too): its operation and number, then its name; a solo mission its operation's name, then its own.
    if (MultiPlayer() != nullptr && !MCCoopIds::Played())
    {
        eyebrow =
            std::format(NamedFormat, std::format(NamedFormat, RoomPlace(), logistics->Room.Name()), mission.Title);
    }
    else if (mission.Mission > 0)
    {
        eyebrow = std::format(EyebrowFormat, mission.Operation, mission.Mission, mission.Title);
    }
    else
    {
        eyebrow = mission.OperationName.empty() ? mission.Title
                                                : std::format(NamedFormat, mission.OperationName, mission.Title);
    }
}

void MCResultsMenu::ReadPicturesAhead()
{
    EndPictures().reset();
    NextMap().reset();
    const std::shared_ptr<MCScenario> scenario = Scenario();
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    // No menus running (a test's mission, started without them): the results read theirs as they show.
    if (scenario == nullptr || !menus.has_value())
    {
        return;
    }

    // As the results list them: a campaign's or solo mission's the player's pilots, a match's every pilot.
    const bool match = MultiPlayer() != nullptr;
    const bool classic = MCMenusStyle::Classic();
    std::vector<std::string> sources = classic ? MCResultsClassic::Pictures(!MCMissionEnd::CampaignResults())
                                               : std::vector<std::string>(OwnPictures.begin(), OwnPictures.end());

    for (uint32_t number = 1; number <= scenario->NumWarriors(); number++)
    {
        const std::shared_ptr<MCMechWarrior> warrior = scenario->Warrior(number);

        if (warrior == nullptr || (!match && warrior->OnHomeTeam() == 0))
        {
            continue;
        }

        sources.push_back(MCCampaignMenu::PilotSource(warrior->Picture));

        if (const std::shared_ptr<MCMover> mover = MoverOf(*warrior); mover != nullptr)
        {
            if (const std::string outline = BattleOutline(*mover); !outline.empty())
            {
                sources.push_back(classic ? outline + std::string(MCRmlArt::AsBattleCard) : outline);
            }
        }
    }

    EndPictures() = MCRmlArt::ReadAhead(sources, menus->get().Hd(), menus->get().Files());
    // Under the loading bar: made now, the menus' readers and the game's thread in turn.
    EndPictures()->Finish();
}

void MCResultsMenu::ReadMapAhead(std::string_view scenario)
{
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    if (!menus.has_value())
    {
        NextMap().reset();
        return;
    }

    const std::array sources{std::format("{}{}", MCRmlArt::MapScheme, scenario)};
    NextMap() = MCRmlArt::ReadAhead(sources, menus->get().Hd(), menus->get().Files());
}

void MCResultsMenu::Show(MCMissionResults results)
{
    MCResultsScreen& screen = MCRmlFlow::Needed(TheScreen(), "the results", MCRmlFlow::MCOn::Mission);
    screen.SetUp(std::move(results));
    screen.Layer().Context().Update();
    screen.Show();
}

bool MCResultsMenu::Up()
{
    const MCOptionalRef<MCResultsScreen> screen = Screen();
    return screen.has_value() && screen->get().Shown();
}

bool MCResultsMenu::Finished()
{
    const MCOptionalRef<MCResultsScreen> screen = Screen();
    return screen.has_value() && screen->get().Finished();
}

void MCResultsMenu::Close()
{
    if (const std::shared_ptr<MCResultsScreen> screen = TheScreen().Lock(); screen != nullptr)
    {
        screen->Close();
    }

    TheScreen().reset();
    EndPictures().reset();
}

MCOptionalRef<MCResultsScreen> MCResultsMenu::Screen()
{
    return MCRmlFlow::Alive(TheScreen());
}
