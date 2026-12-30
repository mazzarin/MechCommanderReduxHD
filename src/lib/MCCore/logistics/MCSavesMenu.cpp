#include "stdafx.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCMainMenuModel.h"
#include "ai/MCMoveGeometry.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCModsAsk.h"
#include "logistics/MCRegistrySettings.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCFanCampaign.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "save/MCMissionLaunch.h"
#include "save/MCMissionSave.h"
#include "save/MCMissionSaveFile.h"
#include "save/MCQuickSave.h"
#include "sound/MCSoundSystem.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/SystemInterface.h>

namespace
{
    constexpr const char* ScreenDocument = "saves.rml";
    constexpr const char* DialogDocument = "saves_dialog.rml";
    constexpr const char* ScreenModel = "saves";
    constexpr const char* DialogModel = "saves_dialog";
    /// <summary>The campaign screens' music, as the old screens play it again after a load or a save.</summary>
    constexpr int32_t LogisticsMusic = 0x16;
    /// <summary>The page's map, and the force's mark on it (its word at its left on the map's right half).</summary>
    constexpr const char* MapId = "map";
    constexpr const char* ForceId = "force";
    constexpr const char* ForceWordLeft = "word-left";
    constexpr float MapMiddle = 0.5f;
    constexpr std::string_view PixelsFormat = "{}px";
    constexpr const char* ListId = "list";
    constexpr const char* RowClass = "list-row";
    constexpr const char* NameId = "name";
    /// <summary>Port-only (SPEC-menus.md, "LOAD GAME"): the campaigns with saves, at the saves' left.</summary>
    constexpr const char* ChoiceListId = "choice-list";
    /// <summary>The eyebrow: where the screen was opened from (BACK goes there).</summary>
    constexpr std::string_view FromMainMenu = "Main menu";
    constexpr std::string_view FromCampaigns = "Campaigns";
    constexpr std::string_view FromSolos = "Solo missions";
    constexpr std::string_view BetweenMissions = "Between missions";
    /// <summary>Over a battle: the pause it was opened from.</summary>
    constexpr std::string_view Paused = "Paused";
    /// <summary>The list's place with no saves to show: none at all (LOAD GAME), none of the campaign played (SAVE GAME).</summary>
    constexpr std::string_view NoSavesText = "No saves yet.";
    constexpr std::string_view NoCampaignSavesText = "No saves in this campaign yet.";
    constexpr std::string_view NoSoloSavesText = "No saves in this mission yet.";
    /// <summary>A single mission's save's campaign, under its name.</summary>
    constexpr std::string_view SoloText = "Solo mission";
    /// <summary>A removed fan campaign's save's facts: "Exodus was removed.".</summary>
    constexpr std::string_view RemovedFormat = "{} was removed.";
    /// <summary>The window's buttons: a question's CANCEL, and its answer (a message's OK).</summary>
    constexpr const char* CancelId = "cancel";
    constexpr const char* AnswerId = "answer";
    /// <summary>What LOAD GAME opens on next (<see cref="MCSavesMenu::OpenLoad"/>); naming nothing, the newest save's.</summary>
    MCSavesScreen::MCOn NextLoad;

    /// <summary>The dot between an operation's number and name.</summary>
    constexpr std::string_view OperationDot = " · ";

    /// <summary>The document's looks: over the menus' painting, or over the battle.</summary>
    constexpr std::array<const char*, 2> MenusClasses = {"stone", "painting"};
    constexpr const char* BattleClass = "over-battle";

    MCGuiHandle<MCSavesScreen>& TheScreen()
    {
        static MCGuiHandle<MCSavesScreen> screen;
        return screen;
    }

    /// <summary>
    /// The one screen both kinds show, LOAD GAME's and SAVE GAME's (MCRmlFlow's make): made on the menus' layer the first
    /// time either is wanted, and kept.
    /// </summary>
    MCGuiHandle<MCRmlScreen> SharedScreen(MCRmlLayer& layer)
    {
        if (const std::shared_ptr<MCSavesScreen> screen = TheScreen().Lock();
            screen == nullptr || screen->WasDestroyed())
        {
            TheScreen() = layer.CreateChild<MCSavesScreen>([](MCSavesScreen&) {});
        }

        return TheScreen();
    }

    void OpenLoadOn(MCSavesScreen::MCOn on)
    {
        NextLoad = std::move(on);

        // Refused while another change runs: the press goes no further, and the next LOAD GAME opens on the newest save's
        // campaign.
        if (!MCScreenFlow::Open(MCMenuScreens::Load()))
        {
            NextLoad = {};
        }
    }

    /// <summary>The screen's preparation's read, which the list's filling follows.</summary>
    constexpr std::string_view ReadPart = "menus.read";

    /// <summary>A row's SAVED: "Before", "During" or "After" the mission, or "Named".</summary>
    std::string_view WhenText(MCSaves::MCWhen when)
    {
        switch (when)
        {
            case MCSaves::MCWhen::Before:
                return "Before";
            case MCSaves::MCWhen::After:
                return "After";
            case MCSaves::MCWhen::InMission:
                return "During";
            case MCSaves::MCWhen::Named:
                break;
        }

        return "Named";
    }

    /// <summary>The picked save's SAVED: "Before the mission", "After the mission", "In mission 12:40", "Named".</summary>
    std::string SavedText(const MCSaves::MCSave& save)
    {
        switch (save.When)
        {
            case MCSaves::MCWhen::Before:
                return "Before the mission";
            case MCSaves::MCWhen::After:
                return "After the mission";
            case MCSaves::MCWhen::InMission:
                return std::format("In mission {}", MCSaves::BattleTimeText(save.InMission->Time));
            case MCSaves::MCWhen::Named:
                break;
        }

        return "Named";
    }

    /// <summary>
    /// What a save's row is named: the mission of one the game wrote, "Quick save", or the player's name for it; among
    /// several single missions' (<paramref name="manyMissions"/>), each its own quick save's: "Quick save: Ace Hunt".
    /// </summary>
    std::string RowName(const MCSaves::MCSave& save, bool manyMissions)
    {
        if (save.IsQuick())
        {
            return manyMissions ? std::format("{}: {}", MCSavesMenu::QuickText, save.MissionName)
                                : std::string(MCSavesMenu::QuickText);
        }

        return save.Read && (save.When == MCSaves::MCWhen::Before || save.When == MCSaves::MCWhen::After)
                   ? save.MissionName
                   : save.Name;
    }

    std::string Trimmed(std::string_view text)
    {
        const size_t first = text.find_first_not_of(' ');
        return first == std::string_view::npos
                   ? std::string()
                   : std::string(text.substr(first, text.find_last_not_of(' ') - first + 1));
    }

    /// <summary>The campaign the logistics plays (CurPlanet: Port Arthur's, or Cermak's in the expansion).</summary>
    MCSaves::MCCampaign PlayedCampaign()
    {
        return CurPlanet == 0 ? MCSaves::MCCampaign::Original : MCSaves::MCCampaign::Expansion;
    }

    double RmlNow()
    {
        Rml::SystemInterface* system = Rml::GetSystemInterface();
        return system != nullptr ? system->GetElapsedTime() : 0.0;
    }

    /// <summary>List <paramref name="id"/>'s rows as RmlUi made them from the model (its template, hidden, left out).</summary>
    Rml::ElementList RowsOf(Rml::ElementDocument& document, const char* id)
    {
        Rml::ElementList rows;

        if (Rml::Element* list = document.GetElementById(id); list != nullptr)
        {
            list->GetElementsByClassName(rows, RowClass);
        }

        std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });
        return rows;
    }

    /// <summary>Row <paramref name="row"/> of list <paramref name="id"/> (none past its rows).</summary>
    MCOptionalRef<Rml::Element> RowOf(Rml::ElementDocument& document, const char* id, int row)
    {
        const Rml::ElementList rows = RowsOf(document, id);
        return row >= 0 && static_cast<size_t>(row) < rows.size()
                   ? MCOptionalRef<Rml::Element>(*rows[static_cast<size_t>(row)])
                   : std::nullopt;
    }

    /// <summary>Whether <paramref name="element"/> is in list <paramref name="id"/>.</summary>
    bool InList(Rml::ElementDocument& document, const char* id, MCOptionalRef<Rml::Element> element)
    {
        const Rml::Element* list = document.GetElementById(id);
        return list != nullptr && element.has_value() && list->Contains(&element->get());
    }
}

// MCSavesMenu

std::string MCSavesMenu::WhatText(const MCSaves::MCSave& save)
{
    // Port-only (SPEC-mission-save.md): a battle's by the player's name for it, as one mission may have many.
    if (!save.Read || (save.InMission.has_value() && !save.IsQuick()))
    {
        return save.Name + ".";
    }

    // Port-only (SPEC-mission-save.md): a single mission's has no operation.
    return save.InMission.has_value() && save.InMission->Solo.has_value()
               ? save.MissionName + "."
               : std::format("Operation {}, Mission {}: {}.", save.Operation, save.Mission, save.MissionName);
}

std::string MCSavesMenu::WhenSentence(const MCSaves::MCSave& save)
{
    const std::string date = MCSaves::Game().DateSentence(save.Saved);
    std::string text = "Saved";

    if (save.Read && save.When == MCSaves::MCWhen::Before)
    {
        text += " before the mission";
    }
    else if (save.Read && save.When == MCSaves::MCWhen::After)
    {
        text += " after the mission";
    }
    else if (save.Read && save.When == MCSaves::MCWhen::InMission)
    {
        text += std::format(" {} into the mission", MCSaves::BattleTimeText(save.InMission->Time));
    }
    else if (save.Read)
    {
        text += std::format(" as {}", save.Name);
    }

    return text + (date.empty() ? "." : std::format("{}{}.", save.Read ? ", " : " ", date));
}

// MCSavesDialog

MCSavesDialog::MCSavesDialog()
{
    SetDocument(DialogDocument);
    Modal = true;
}

MCSavesDialog::~MCSavesDialog() = default;

void MCSavesDialog::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, DialogModel);
    _Model->Value("question", _Say.Question);
    _Model->Value("first", _Say.First);
    _Model->Value("second", _Say.Second);
    _Model->Value("answer", _Say.Answer);
    _Model->Value("asks", _Say.Asks);
}

void MCSavesDialog::OnLoaded(Rml::ElementDocument& /*document*/)
{
    OnClick(CancelId,
            [this]
            {
                if (Back)
                {
                    Back();
                }
            });
    OnClick(AnswerId, [this] { Answer(); });
}

void MCSavesDialog::Ask(MCSay say)
{
    _Say = std::move(say);
    // A question opens on CANCEL (FirstFocus), a message on its answer.
    _EnterAnswers = !_Say.Asks;
    SetKeys();

    // Escape is a question's CANCEL, and a message's OK.
    Back = _Say.Asks ? std::function<void()>([this] { Hide(); }) : std::function<void()>([this] { Answer(); });

    if (_Model != nullptr)
    {
        _Model->Changed();
    }

    if (!Document().has_value())
    {
        // Port-only (stage 9): no 1998 question in its place.
        if (const auto opened = Open(); !opened)
        {
            MCRmlFlow::Broken(std::format("the saves' window can't open ({}): {}", _Say.Question, opened.error()));
        }
    }
    else
    {
        // Its words in before it shows, so its first frame says them.
        Layer().Context().Update();
        Show();
    }

    _ShownAt = RmlNow();
}

void MCSavesDialog::OnFrame()
{
    if (!Shown())
    {
        return;
    }

    if (_Say.ClosesAfter > 0 && RmlNow() - _ShownAt >= _Say.ClosesAfter)
    {
        Answer();
        return;
    }

    // A question's hint line follows the focus as the keys move it between CANCEL and the answer.
    Rml::Element* answer = Document().has_value() ? Document()->get().GetElementById(AnswerId) : nullptr;

    if (const bool onAnswer = answer != nullptr && Layer().Context().GetFocusElement() == answer;
        _Say.Asks && onAnswer != _EnterAnswers)
    {
        _EnterAnswers = onAnswer;
        SetKeys();
        ShowKeys();
    }
}

void MCSavesDialog::SetKeys()
{
    // Enter presses what has the focus: the hint names it while that's the answer (CANCEL is Escape's already).
    Keys.clear();

    if (_EnterAnswers)
    {
        Keys.push_back({"Enter", _Say.Answer});
    }

    if (_Say.Asks)
    {
        Keys.push_back({"Esc", "Cancel"});
    }
}

MCOptionalRef<Rml::Element> MCSavesDialog::FirstFocus(Rml::ElementDocument& document)
{
    if (_Say.Asks)
    {
        if (Rml::Element* cancel = document.GetElementById(CancelId); cancel != nullptr)
        {
            return *cancel;
        }
    }

    return MCRmlScreen::FirstFocus(document);
}

void MCSavesDialog::Answer()
{
    // Hidden first, inside its own click (the kit pins the window while its press runs), then its action.
    const std::function<void()> answered = std::move(_Say.Answered);
    _Say.Answered = nullptr;
    _Say.ClosesAfter = 0;
    Hide();

    if (answered)
    {
        answered();
    }
}

void MCSavesDialog::OnDestroy()
{
    _Model.reset();
    MCRmlScreen::OnDestroy();
}

// MCSavesScreen

MCSavesScreen::MCSavesScreen(MCPlace place) : _Place(place)
{
    SetDocument(ScreenDocument);
}

MCSavesScreen::~MCSavesScreen() = default;

void MCSavesScreen::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, ScreenModel);
    MCRmlModel& model = *_Model;
    model.Value("eyebrow", _Eyebrow);
    model.Value("title", _Title);
    model.Value("count", _Count);
    model.Value("empty", _Empty);
    model.Value("does", _Does);
    model.Value("saving", _Saving);
    model.Value("canDelete", _CanDelete);
    model.Value("canMain", _CanMain);
    model.Value("shown", _PickShown);
    model.Value("picked", _Picked);
    model.Value("name", _Name);
    model.Value("pickEyebrow", _PickEyebrow);
    model.Value("pickHeading", _PickHeading);
    model.Value("pickCampaign", _PickCampaign);
    model.Value("pickOperation", _PickOperation);
    model.Value("pickMission", _PickMission);
    model.Value("pickSaved", _PickSaved);
    model.Value("pickPoints", _PickPoints);
    model.Value("pickDate", _PickDate);
    model.Value("pickMods", _PickMods);
    model.Value("forceShown", _ForceShown);
    model.Value("pickRemoved", _PickRemoved);
    model.Value("chosen", _Chosen);
    model.List("rows", _Rows, std::pair{"mission", &MCRow::Mission}, std::pair{"when", &MCRow::When},
               std::pair{"points", &MCRow::Points}, std::pair{"date", &MCRow::Date},
               std::pair{"removed", &MCRow::Removed});
    model.List("choices", _Choices, std::pair{"name", &MCChoice::Name});
    model.Event("choose",
                [this](const Rml::VariantList& arguments)
                {
                    if (!arguments.empty())
                    {
                        Choose(arguments.front().Get<int>());
                    }
                });
    model.Event("pick",
                [this](const Rml::VariantList& arguments)
                {
                    if (!arguments.empty())
                    {
                        Pick(arguments.front().Get<int>());
                    }
                });
}

void MCSavesScreen::OnLoaded(Rml::ElementDocument& document)
{
    if (InBattle())
    {
        for (const char* menus : MenusClasses)
        {
            document.SetClass(menus, false);
        }

        document.SetClass(BattleClass, true);
    }

    OnClick("back",
            [this]
            {
                if (Back && !Writing())
                {
                    Back();
                }
            });
    OnClick("delete", [this] { PressDelete(); });
    OnClick("main", [this] { PressMain(); });
}

MCOptionalRef<Rml::Element> MCSavesScreen::FirstFocus(Rml::ElementDocument& document)
{
    // SAVE GAME: the name, to type; LOAD GAME: the picked save, to load.
    if (_Saving)
    {
        if (Rml::Element* name = document.GetElementById(NameId); name != nullptr)
        {
            return *name;
        }
    }

    // LOAD GAME: the chosen campaign in view in its list too (it opens on the newest save's, which may be far down).
    if (const MCOptionalRef<Rml::Element> chosen = ChosenRow(); chosen.has_value())
    {
        chosen->get().ScrollIntoView(Rml::ScrollAlignment::Nearest);
    }

    if (const MCOptionalRef<Rml::Element> picked = RowOf(document, ListId, _Picked); picked.has_value())
    {
        return picked;
    }

    return MCRmlScreen::FirstFocus(document);
}

void MCSavesScreen::SetUp(MCMode mode, const MCOn& on)
{
    EnsureRegistryVersion();
    _Mode = mode;
    _Saving = mode == MCMode::Save;
    // The saves as the opening's look found them (Kind's saves.look).
    MCSaves::Game().Update();
    ReadChoices();
    // CAMPAIGNS' LOAD opens it on its campaign, SOLO MISSIONS' on its mission; the main menu's on none.
    _Eyebrow = _Saving                   ? BetweenMissions
               : on.Campaign.has_value() ? FromCampaigns
               : on.Solo.has_value()     ? FromSolos
                                         : FromMainMenu;
    _Title = _Saving ? "Save game" : "Load game";
    _Does = _Saving ? "Save" : "Load";
    _Name = _Saving ? MCSaves::FreeName().value_or(std::string()) : std::string();
    _Picked = -1;
    _Chosen = -1;
    _Solos = false;

    if (_Saving)
    {
        _Campaign = on.Campaign;
        _Package = on.Campaign.has_value() ? on.Package : std::nullopt;
        Fill(std::nullopt, std::nullopt);
        return;
    }

    // LOAD GAME: the campaign asked for, else the one played last (a save loaded since the newest was written tells it,
    // else the newest save), else the first.
    const auto chosen = [this](MCSaves::MCCampaign slot, const std::optional<std::string>& of)
    {
        return std::ranges::find_if(_Choices, [&](const MCChoice& choice)
                                    { return !choice.Solos && choice.Campaign == slot && choice.Package == of; });
    };

    const auto solos = std::ranges::find_if(_Choices, &MCChoice::Solos);
    auto found = on.Campaign.has_value() ? chosen(*on.Campaign, on.Package)
                 : on.Solo.has_value()   ? solos
                                         : _Choices.end();

    if (found == _Choices.end())
    {
        if (const std::optional<MCSaves::MCListedUnder> loaded = MCSaves::Game().LoadedSinceSaved(); loaded.has_value())
        {
            found = loaded->Solos ? solos : chosen(loaded->Campaign, loaded->Package);
        }
    }

    if (found == _Choices.end())
    {
        const std::vector<MCSaves::MCSave>& saves = MCSaves::Game().All();

        if (const auto newest = std::ranges::find_if(saves, &MCSaves::MCSave::Read); newest != saves.end())
        {
            found = newest->IsSolo() ? solos : chosen(newest->Campaign, newest->Package);
        }
    }

    if (found == _Choices.end())
    {
        found = _Choices.begin();
    }

    _Campaign.reset();
    _Package.reset();

    if (found != _Choices.end())
    {
        _Chosen = static_cast<int>(found - _Choices.begin());
        ShowChoice(*found);
    }

    std::optional<std::string> pick;

    if (on.Solo.has_value())
    {
        if (const auto saves = MCSaves::Game().OfSolo(*on.Solo, on.Package); !saves.empty())
        {
            pick = saves.front().get().Name;
        }
    }

    Fill(pick, on.Package);
}

void MCSavesScreen::ShowChoice(const MCChoice& choice)
{
    _Solos = choice.Solos;
    _Campaign = choice.Campaign;
    _Package = choice.Package;
}

bool MCSavesScreen::Shows(const MCChoice& choice) const
{
    return choice.Solos == _Solos && (_Solos || (choice.Campaign == _Campaign && choice.Package == _Package));
}

void MCSavesScreen::SetUpInBattle(MCMode mode)
{
    EnsureRegistryVersion();
    // A quick save under way is in the list too.
    MCQuickSave::Finish();
    MCSaves::Game().Look();
    _Mode = mode;
    _Saving = mode == MCMode::Save;
    _Eyebrow = Paused;
    _Title = _Saving ? "Save game" : "Load game";
    _Does = _Saving ? "Save" : "Load";
    _Picked = -1;
    _Chosen = -1;
    _Choices.clear();

    if (const MCOptionalRef<const MCMissionLaunch> launch = Mission()->Launch(); launch.has_value())
    {
        _Campaign = static_cast<MCSaves::MCCampaign>(launch->get().Planet);
        _Package = launch->get().Package;
        _SoloMission = launch->get().SoloFile;
        _Solos = _SoloMission.has_value();
        _Name = _Saving ? MCSaves::BattleName(*launch, ScenarioTime) : std::string();
    }

    Fill(std::nullopt, std::nullopt);
}

std::vector<std::reference_wrapper<const MCSaves::MCSave>> MCSavesScreen::SavesShown() const
{
    const MCSaves& saves = MCSaves::Game();

    if (_Solos)
    {
        return _SoloMission.has_value() ? saves.OfSolo(*_SoloMission, _Package) : saves.OfSolos();
    }

    // Port-only (SPEC-campaigns.md): the campaign's own (its package's); none with no campaign to show.
    return _Campaign.has_value() ? saves.Of(_Campaign, _Package)
                                 : std::vector<std::reference_wrapper<const MCSaves::MCSave>>();
}

std::optional<MCSaves::MCSave> MCSavesScreen::ThisSave() const
{
    if (InBattle())
    {
        const MCOptionalRef<const MCMissionLaunch> launch = Mission()->Launch();
        return launch.has_value() ? std::optional(MCSaves::Unsaved(*launch, ScenarioTime)) : std::nullopt;
    }

    return GlobalLog() != nullptr ? std::optional(MCSaves::Unsaved(PlayedCampaign(), GlobalLog()->CurrentMission,
                                                                   static_cast<uint32_t>(std::max(ResourcePoints, 0))))
                                  : std::nullopt;
}

void MCSavesScreen::ReadChoices()
{
    _Listed.clear();

    for (const MCMainMenuModel::MCCampaignEntry& entry : MCMainMenuModel::Campaigns().Campaigns)
    {
        _Listed.push_back(MCChoice{.Campaign = entry.Campaign, .Package = entry.Package, .Name = entry.Name});
    }

    ListChoices();
}

void MCSavesScreen::ListChoices()
{
    _Choices.clear();

    if (_Saving)
    {
        return;
    }

    const std::vector<MCSaves::MCSave>& saves = MCSaves::Game().All();
    const auto readOf = [&saves](const MCChoice& choice)
    {
        return std::ranges::any_of(saves,
                                   [&](const MCSaves::MCSave& save)
                                   {
                                       return save.Read && !save.IsSolo() && save.Campaign == choice.Campaign &&
                                              save.Package == choice.Package;
                                   });
    };

    // A save that can't be read is every campaign's of its data (MCSaves::Of): listed under its data's first campaign
    // when none of its campaigns has one that can.
    const auto onlyUnread = [&saves](const std::optional<std::string>& package)
    {
        return std::ranges::any_of(saves, [&](const MCSaves::MCSave& save)
                                   { return !save.Read && save.Package == package; }) &&
               std::ranges::none_of(saves, [&](const MCSaves::MCSave& save)
                                    { return save.Read && !save.IsSolo() && save.Package == package; });
    };

    for (size_t index = 0; index < _Listed.size(); index++)
    {
        const MCChoice& choice = _Listed[index];
        const bool first = std::ranges::find(_Listed, choice.Package, &MCChoice::Package) == _Listed.begin() + index;

        if (readOf(choice) || (first && onlyUnread(choice.Package)))
        {
            _Choices.push_back(choice);
        }
    }

    // A package CAMPAIGNS doesn't list (removed, and not the updater's): its saves' campaigns after CAMPAIGNS' own, those
    // read first, then one for saves that can't be read.
    for (const bool read : {true, false})
    {
        for (const MCSaves::MCSave& save : saves)
        {
            const MCSaves::MCCampaign campaign = save.Read ? save.Campaign : MCSaves::MCCampaign::Original;
            const bool listed = std::ranges::find(_Listed, save.Package, &MCChoice::Package) != _Listed.end();
            const bool chosen = std::ranges::any_of(
                _Choices, [&](const MCChoice& choice)
                { return choice.Package == save.Package && (!read || choice.Campaign == campaign); });

            if (save.Read == read && !save.IsSolo() && !listed && !chosen)
            {
                _Choices.push_back(
                    MCChoice{.Campaign = campaign, .Package = save.Package, .Name = NameOf(campaign, save.Package)});
            }
        }
    }

    // Port-only (SPEC-mission-save.md): last, the single missions, every package's together.
    if (std::ranges::any_of(saves, &MCSaves::MCSave::IsSolo))
    {
        _Choices.push_back(MCChoice{.Name = std::string(MCSavesMenu::SolosText), .Solos = true});
    }
}

std::string MCSavesScreen::NameOf(MCSaves::MCCampaign campaign, const std::optional<std::string>& package) const
{
    if (const auto listed = std::ranges::find_if(_Listed, [&](const MCChoice& choice)
                                                 { return choice.Campaign == campaign && choice.Package == package; });
        listed != _Listed.end())
    {
        return listed->Name;
    }

    return MCMainMenuModel::NamesOf(campaign, package, MCMainMenuModel::KnownPackages()).Whole;
}

void MCSavesScreen::Choose(int choice)
{
    if (choice < 0 || static_cast<size_t>(choice) >= _Choices.size() || choice == _Chosen)
    {
        return;
    }

    _Chosen = choice;
    ShowChoice(_Choices[static_cast<size_t>(choice)]);
    Fill(std::nullopt, std::nullopt);

    // Its saves from the top, its newest picked.
    if (const MCOptionalRef<Rml::ElementDocument> document = Document(); document.has_value())
    {
        if (Rml::Element* list = document->get().GetElementById(ListId); list != nullptr)
        {
            list->SetScrollTop(0.0f);
        }
    }
}

void MCSavesScreen::StepChoice(int step)
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (_Choices.empty() || !document.has_value())
    {
        return;
    }

    // To the list's ends, where nothing moves, as SOLO MISSIONS' sources step (6 Dec).
    const int next = std::clamp(_Chosen + step, 0, static_cast<int>(_Choices.size()) - 1);

    if (next == _Chosen)
    {
        Layer().Kit().Play(MCRmlKit::OffClickSound);
        return;
    }

    const bool onCampaigns = InList(document->get(), ChoiceListId, MCOptionalOf(Layer().Context().GetFocusElement()));
    Layer().Kit().Play(MCRmlKit::TabSound);
    Choose(next);
    // The new rows made first (the model's change), then the keys' focus where it was: the campaigns, or the saves.
    Layer().Context().Update();
    FocusList(onCampaigns);
}

bool MCSavesScreen::FocusList(bool campaigns)
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return false;
    }

    const MCOptionalRef<Rml::Element> row = campaigns ? ChosenRow() : RowOf(document->get(), ListId, _Picked);

    if (!row.has_value() || !row->get().Focus(true))
    {
        return false;
    }

    row->get().ScrollIntoView(Rml::ScrollAlignment::Nearest);
    return true;
}

MCOptionalRef<Rml::Element> MCSavesScreen::ChosenRow() const
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    return document.has_value() ? RowOf(document->get(), ChoiceListId, _Chosen) : std::nullopt;
}

std::optional<std::string> MCSavesScreen::PickedSave() const
{
    if (_Picked < 0 || static_cast<size_t>(_Picked) >= _Names.size())
    {
        return std::nullopt;
    }

    return _Names[static_cast<size_t>(_Picked)];
}

std::optional<std::string> MCSavesScreen::PickedPackage() const
{
    if (_Picked < 0 || static_cast<size_t>(_Picked) >= _Packages.size())
    {
        return std::nullopt;
    }

    return _Packages[static_cast<size_t>(_Picked)];
}

void MCSavesScreen::Fill(std::optional<std::string> keep, const std::optional<std::string>& keepPackage)
{
    std::vector<std::reference_wrapper<const MCSaves::MCSave>> saves = SavesShown();

    // SAVE GAME: the player's own first (what a name writes over), then the game's, each newest first.
    if (_Saving)
    {
        std::ranges::stable_partition(
            saves, [](const MCSaves::MCSave& save)
            { return !save.Read || save.When == MCSaves::MCWhen::Named || save.When == MCSaves::MCWhen::InMission; });
    }

    _Names.clear();
    _Packages.clear();
    _Rows.clear();

    for (const MCSaves::MCSave& save : saves)
    {
        _Names.push_back(save.Name);
        _Packages.push_back(save.Package);

        // A removed campaign's save: its numbers, else its name; REMOVED in place of its facts.
        if (save.Removed)
        {
            _Rows.push_back(MCRow{
                .Mission = save.Read && save.When != MCSaves::MCWhen::Named && save.Operation > 0
                               ? MCMainMenuModel::Stands(save.Operation, save.Mission)
                               : save.Name,
                .Removed = true,
            });
            continue;
        }

        _Rows.push_back(MCRow{
            .Mission = RowName(save, _Solos && !_SoloMission.has_value()),
            .When = save.Read ? std::string(WhenText(save.When)) : std::string(),
            .Points = save.Read ? MCSaves::PointsText(save.ResourcePoints) : std::string(),
            .Date = MCSaves::Game().DateText(save.Saved),
        });
    }

    std::optional<size_t> kept;

    for (size_t index = 0; keep.has_value() && index < _Names.size() && !kept.has_value(); index++)
    {
        if (_Names[index] == *keep && _Packages[index] == keepPackage)
        {
            kept = index;
        }
    }

    if (kept.has_value())
    {
        _Picked = static_cast<int>(*kept);
    }
    else
    {
        // LOAD GAME picks the newest; SAVE GAME none (SAVE makes a new save).
        _Picked = !_Saving && !_Names.empty() ? 0 : -1;
    }

    _Revision = MCSaves::Game().Revision();
    ShowPick();
    SetControls();
    Changed();
}

void MCSavesScreen::ShowPick()
{
    std::optional<MCSaves::MCSave> shown;
    const std::optional<std::string> picked = PickedSave();
    _PickEyebrow.clear();
    _PickRemoved.clear();
    _Force.reset();
    _ForceSide = 0.0f;

    if (picked.has_value())
    {
        if (const MCOptionalRef<const MCSaves::MCSave> save = MCSaves::Game().Find(*picked, PickedPackage());
            save.has_value())
        {
            shown = save->get();
        }
    }
    else if (_Saving)
    {
        // Nothing picked on SAVE GAME: the save SAVE makes.
        shown = ThisSave();
        _PickEyebrow = shown.has_value() ? "This save" : "";
    }

    _PickShown = shown.has_value();
    // SAVE GAME's "This save" has those the campaign plays with.
    const std::shared_ptr<const MCModSet> held = _PickEyebrow.empty() ? nullptr : MCFanCampaign::HeldData().Mods;
    _PickMods = !shown.has_value()        ? std::string()
                : held != nullptr         ? MCMods::NamesText(held->Names)
                : shown->Mods.has_value() ? MCMods::NamesText(shown->Mods->Names)
                                          : std::string();
    // Its campaign named as CAMPAIGNS names it (SAVE GAME's "This save": the one played, of the data in play).
    const std::optional<std::string> shownPackage = !shown.has_value()     ? std::nullopt
                                                    : _PickEyebrow.empty() ? shown->Package
                                                                           : _Package;

    // Port-only (SPEC-campaigns.md): a removed campaign's save says so, in place of its facts, LOAD off.
    if (shown.has_value() && shown->Removed)
    {
        const std::vector<MCFanCampaign::MCPackage> known = MCMainMenuModel::KnownPackages();
        const auto package = std::ranges::find(known, shown->Package, &MCFanCampaign::MCPackage::Id);
        _PickHeading = !_Rows.empty() && _Picked >= 0 ? _Rows[static_cast<size_t>(_Picked)].Mission : shown->Name;
        _PickCampaign = NameOf(shown->Campaign, shownPackage);
        _PickRemoved =
            std::vformat(RemovedFormat, std::make_format_args(package != known.end() ? package->Title : _PickCampaign));
        _PickOperation.clear();
        _PickMission.clear();
        _PickSaved.clear();
        _PickPoints.clear();
        _PickDate.clear();
        _Map.Want(*this, std::string());
        return;
    }

    const bool read = shown.has_value() && shown->Read;
    _Force = read && shown->InMission.has_value() ? shown->InMission->Force : std::nullopt;
    _PickHeading = !shown.has_value() ? std::string() : read ? shown->MissionName : shown->Name;
    // Port-only (SPEC-mission-save.md): a single mission's has no campaign, and no place in one.
    const bool placed = read && !shown->IsSolo();
    _PickCampaign = placed ? NameOf(shown->Campaign, shownPackage) : read ? std::string(SoloText) : std::string();
    _PickOperation = !placed ? std::string()
                     : shown->OperationName.empty()
                         ? std::to_string(shown->Operation)
                         : std::format("{}{}{}", shown->Operation, OperationDot, shown->OperationName);
    _PickMission = placed ? std::to_string(shown->Mission) : std::string();
    _PickSaved = read ? SavedText(*shown) : std::string();
    _PickPoints = read ? MCSaves::PointsText(shown->ResourcePoints) : std::string();
    _PickDate = !shown.has_value()     ? std::string()
                : _PickEyebrow.empty() ? MCSaves::Game().DateText(shown->Saved)
                                       : std::string("Now");
    // Port-only (SPEC-menus.md: no late read): its mission's map, read ahead (MCRmlPictureSlot); the game's thread read
    // and decoded it as it was picked, then again to draw it.
    _Map.Want(*this, read && !shown->Scenario.empty() ? MCRmlArt::MapSource(shown->Scenario, shown->Package, shown->Map)
                                                      : std::string());
}

void MCSavesScreen::PlaceForce()
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    Rml::Element* map = document.has_value() ? document->get().GetElementById(MapId) : nullptr;
    Rml::Element* force = document.has_value() ? document->get().GetElementById(ForceId) : nullptr;

    if (map == nullptr || force == nullptr)
    {
        return;
    }

    const bool shown = _Force.has_value() && !_Map.Drawn().empty() && _Map.Drawn() == _Map.Wanted();

    if (shown != _ForceShown)
    {
        _ForceShown = shown;
        _Model->Changed("forceShown");
    }

    // The map as drawn, a square at the element's top left as large as it has room for (MapFit; the pictures' sides are
    // within 1 in 80 of each other).
    const Rml::Vector2f room = map->GetBox().GetSize();

    if (const float side = std::min(room.x, room.y); shown && side != _ForceSide)
    {
        _ForceSide = side;
        force->SetProperty("left", std::format(PixelsFormat, _Force->X * side));
        force->SetProperty("top", std::format(PixelsFormat, _Force->Y * side));
        force->SetClass(ForceWordLeft, _Force->X > MapMiddle);
    }
}

void MCSavesScreen::SetControls()
{
    // LOAD GAME counts every campaign's saves (its campaigns at its left), SAVE GAME and a battle's the campaign
    // played's.
    const bool onlyPlayed = _Saving || InBattle();
    const size_t count = onlyPlayed ? _Rows.size() : MCSaves::Game().All().size();
    _Count = count == 0 ? std::string("No saves") : count == 1 ? std::string("1 save") : std::format("{} saves", count);
    _Empty = !onlyPlayed ? NoSavesText : _Solos ? NoSoloSavesText : NoCampaignSavesText;
    _CanDelete = _Picked >= 0;
    _CanMain = _Saving || (_Picked >= 0 && _PickRemoved.empty());

    if (_Saving)
    {
        Keys = {{"Enter", "Save"}, {"Esc", "Back"}};
    }
    else if (!_Rows.empty())
    {
        Keys = {{"Enter", "Load"}, {"Del", "Delete"}, {"Esc", "Back"}};

        // Q and E step the campaigns, with more than one to step to.
        if (_Choices.size() > 1)
        {
            Keys.insert(Keys.begin(), {"Q E", "Campaign"});
        }
    }
    else
    {
        Keys = {{"Esc", "Back"}};
    }

    ShowKeys();
}

void MCSavesScreen::Changed()
{
    if (_Model != nullptr)
    {
        _Model->Changed();
    }
}

void MCSavesScreen::Pick(int row)
{
    const int picked = row >= 0 && static_cast<size_t>(row) < _Rows.size() ? row : -1;

    if (picked == _Picked)
    {
        return;
    }

    _Picked = picked;

    // SAVE GAME: the picked save's name in the box, to write over it.
    if (_Saving && picked >= 0)
    {
        _Name = NameFor(_Names[static_cast<size_t>(picked)]);
    }

    ShowPick();
    SetControls();
    Changed();
}

void MCSavesScreen::PressMain()
{
    if (Writing())
    {
        return;
    }

    if (!_Saving)
    {
        if (const std::optional<std::string> name = PickedSave(); name.has_value() && _CanMain)
        {
            Load(*name, PickedPackage());
        }

        return;
    }

    std::string name = Trimmed(_Name);

    if (name.empty())
    {
        name = UnusedName();
    }

    if (MCSaves::IsGamesName(name))
    {
        Say(MCSavesDialog::MCSay{.Question = std::string(MCSavesMenu::GamesNameText), .Answer = "OK"});
        return;
    }

    // Port-only (Redux HD): the disk asked at the press, not just the list: a save listed by a name differing past
    // ASCII's case, or one another copy of the game saved since, is asked about too (it was written over unasked).
    if (const MCSaves::MCWrittenOver over = MCSaves::Game().WrittenOver(name); over.Exists)
    {
        Say(MCSavesDialog::MCSay{
            .Question = std::string(MCSavesMenu::OverwriteQuestion),
            .First = over.Listed.has_value() ? MCSavesMenu::WhatText(over.Listed->get()) : name + ".",
            .Second = over.Listed.has_value() ? MCSavesMenu::WhenSentence(over.Listed->get()) : std::string(),
            .Answer = "Overwrite",
            .Asks = true,
            .Answered = [this, name] { Save(name); },
        });
        return;
    }

    Save(name);
}

void MCSavesScreen::PressDelete()
{
    if (Writing())
    {
        return;
    }

    const std::optional<std::string> name = PickedSave();
    const std::optional<std::string> package = PickedPackage();
    const MCOptionalRef<const MCSaves::MCSave> save =
        name.has_value() ? MCSaves::Game().Find(*name, package) : MCOptionalRef<const MCSaves::MCSave>();

    if (!save.has_value())
    {
        return;
    }

    Say(MCSavesDialog::MCSay{
        .Question = std::string(MCSavesMenu::DeleteQuestion),
        .First = MCSavesMenu::WhatText(save->get()),
        .Second = MCSavesMenu::WhenSentence(save->get()),
        .Answer = "Delete",
        .Asks = true,
        .Answered =
            [this, name = *name, package]
        {
            // The row after it picked in its place (the one before, for the last).
            std::optional<size_t> index;

            for (size_t row = 0; row < _Names.size() && !index.has_value(); row++)
            {
                if (_Names[row] == name && _Packages[row] == package)
                {
                    index = row;
                }
            }

            std::optional<size_t> next;

            if (index.has_value() && *index + 1 < _Names.size())
            {
                next = *index + 1;
            }
            else if (index.has_value() && *index > 0)
            {
                next = *index - 1;
            }

            if (!MCSaves::Game().Delete(name, package))
            {
                // Still there: its row kept picked, and the window says so.
                Fill(name, package);
                Say(MCSavesDialog::MCSay{.Question = std::string(MCSavesMenu::DeleteFailedText), .Answer = "OK"});
                return;
            }

            // LOAD GAME: a campaign left with no save goes from its list, the one after it shown (the one before, for
            // the last), its newest picked.
            if (!_Saving && !InBattle() && Gone())
            {
                return;
            }

            Fill(next.has_value() ? std::optional(_Names[*next]) : std::nullopt,
                 next.has_value() ? _Packages[*next] : std::nullopt);

            // SAVE GAME: NAME follows the new pick, as a picked row's does (the first free name with none left).
            if (_Saving)
            {
                _Name = NameFor(PickedSave());
                Changed();
            }
        },
    });
}

bool MCSavesScreen::Gone()
{
    const int was = _Chosen;
    ListChoices();
    const auto still = std::ranges::find_if(_Choices, [this](const MCChoice& choice) { return Shows(choice); });

    if (still != _Choices.end())
    {
        _Chosen = static_cast<int>(still - _Choices.begin());
        return false;
    }

    _Chosen = -1;
    _Solos = false;
    _Campaign.reset();
    _Package.reset();

    if (_Choices.empty())
    {
        Fill(std::nullopt, std::nullopt);
    }
    else
    {
        Choose(std::min(was, static_cast<int>(_Choices.size()) - 1));
    }

    // The keys' focus on the campaign shown's newest save (its row may be one the list dropped); none left, its campaign.
    Layer().Context().Update();

    if (!FocusList(false))
    {
        FocusList(true);
    }

    return true;
}

bool MCSavesScreen::OnKey(int key, int /*modifiers*/)
{
    if (key == Rml::Input::KI_DELETE)
    {
        PressDelete();
        return true;
    }

    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (_Saving || _Choices.empty() || !document.has_value())
    {
        return false;
    }

    // Port-only (SPEC-menus.md, "LOAD GAME"): Q and E step the campaigns, from either list.
    if (key == Rml::Input::KI_Q || key == Rml::Input::KI_E)
    {
        StepChoice(key == Rml::Input::KI_Q ? -1 : 1);
        return true;
    }

    // Left and Right between the campaigns and the saves (the rows' own moves off: saves.rcss).
    const MCOptionalRef<Rml::Element> focus = MCOptionalOf(Layer().Context().GetFocusElement());

    if ((key == Rml::Input::KI_LEFT || key == Rml::Input::KI_RIGHT) &&
        (InList(document->get(), ChoiceListId, focus) || InList(document->get(), ListId, focus)))
    {
        FocusList(key == Rml::Input::KI_LEFT);
        return true;
    }

    return false;
}

std::string MCSavesScreen::UnusedName() const
{
    const MCOptionalRef<const MCMissionLaunch> launch = InBattle() ? Mission()->Launch() : std::nullopt;
    return launch.has_value() ? MCSaves::BattleName(*launch, ScenarioTime)
                              : MCSaves::FreeName().value_or(std::string());
}

std::string MCSavesScreen::NameFor(const std::optional<std::string>& picked) const
{
    return picked.has_value() && !MCSaves::IsGamesName(*picked) ? *picked : UnusedName();
}

MCSavesDialog& MCSavesScreen::TheDialog()
{
    if (!_Dialog)
    {
        _Dialog = Layer().CreateChild<MCSavesDialog>([](MCSavesDialog&) {});
    }

    return *_Dialog;
}

void MCSavesScreen::ReadFilesAhead()
{
    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
    {
        menus->get().Files().ReadAhead(ScreenDocument);
        menus->get().Files().ReadAhead(DialogDocument);
    }
}

void MCSavesScreen::CloseOver()
{
    if (const std::shared_ptr<MCSavesDialog> dialog = _Dialog.Lock(); dialog != nullptr)
    {
        dialog->Hide();
    }
}

void MCSavesScreen::ReadDialogAhead()
{
    for (const MCScreenChange::MCPiece& piece : TheDialog().Prepare())
    {
        piece.Run();
    }
}

void MCSavesScreen::Say(MCSavesDialog::MCSay say)
{
    TheDialog().Ask(std::move(say));
}

void MCSavesScreen::LeaveAndLoad(const std::string& name, const std::optional<std::string>& package)
{
    const MCOptionalRef<const MCSaves::MCSave> save = MCSaves::Game().Find(name, package);

    if (!save.has_value())
    {
        return;
    }

    Say(MCSavesDialog::MCSay{
        .Question = std::string(MCSavesMenu::LeaveQuestion),
        .First = MCSavesMenu::WhatText(save->get()),
        .Second = MCSavesMenu::WhenSentence(save->get()),
        .Answer = std::string(MCSavesMenu::LoadWord),
        .Asks = true,
        .Answered =
            [name, package]
        {
            if (MCSaves::Game().MadeInMission(name, package))
            {
                MCMissionSave::Play(name, package, MCMissionSave::MCComesIn::Paused);
                return;
            }

            const auto leave = [name, package](const std::shared_ptr<MCModsOpening>& opening)
            { MCMissionSave::LeaveForCampaign(name, package, opening); };

            if (const MCOptionalRef<const MCSaves::MCSave> picked = MCSaves::Game().Find(name, package);
                picked.has_value())
            {
                MCModsAsk::BeforeLoad(picked->get(), false, leave, MCRmlFlow::MCOn::Mission);
            }
            else
            {
                leave(MCMods::Open());
            }
        },
    });
}

void MCSavesScreen::Load(const std::string& name, const std::optional<std::string>& package)
{
    if (InBattle())
    {
        LeaveAndLoad(name, package);
        return;
    }

    // Port-only (Redux HD; SPEC-mission-save.md): one made in a battle goes straight to it.
    if (MCSaves::Game().MadeInMission(name, package))
    {
        MCMissionSave::Play(name, package, MCMissionSave::MCComesIn::Paused);
        return;
    }

    const std::weak_ptr<MCRmlScreen> self = weak_from_this();
    const auto load = [self, name, package](const std::shared_ptr<MCModsOpening>& opening)
    {
        if (const std::shared_ptr<MCRmlScreen> screen = self.lock(); screen != nullptr)
        {
            static_cast<MCSavesScreen&>(*screen).LoadWith(name, package, opening);
        }
    };

    if (const MCOptionalRef<const MCSaves::MCSave> save = MCSaves::Game().Find(name, package); save.has_value())
    {
        MCModsAsk::BeforeLoad(save->get(), false, load);
    }
    else
    {
        load(MCMods::Open());
    }
}

void MCSavesScreen::LoadWith(const std::string& name, const std::optional<std::string>& package,
                             const std::shared_ptr<MCModsOpening>& opening)
{
    const std::weak_ptr<MCRmlScreen> self = weak_from_this();
    // The save loaded live from the press, a step a frame (after the briefing's document); the briefing set up once dark.
    // Port-only (SPEC-campaigns.md): first the game's data changed to its campaign's.
    MCSavedGameLoad load = MCSaves::LoadSavedGameAhead(name, true, opening);
    // Refused, the load's result stays "not loaded": LOAD GAME again, saying so.
    std::vector<MCScreenChange::MCPiece> then = MCCampaignMenu::Ahead();
    std::ranges::move(load.Job, std::back_inserter(then));
    std::vector<MCScreenChange::MCPiece> job{MCMods::ChangePiece(
        package, opening, std::move(then), [why = load.Why](const std::string& refused) { *why = refused; })};
    MCScreenFlow::Change(
        "load game",
        [self, name, opening, result = std::move(load.Result), why = std::move(load.Why)]
        {
            const std::shared_ptr<MCRmlScreen> screen = self.lock();

            if (screen == nullptr)
            {
                return;
            }

            auto& saves = static_cast<MCSavesScreen&>(*screen);
            saves.Hide();

            if (MCMainMenuModel::Played(name, *result))
            {
                MCModsAsk::SayTakenOut(opening);
                return;
            }

            // Refused: LOAD GAME again, saying so.
            saves.Show();
            saves.Say(MCSavesDialog::MCSay{.Question = MCSavesMenu::RefusedLine(*why), .Answer = "OK"});
        },
        std::move(job));
}

void MCSavesScreen::Save(const std::string& name)
{
    // Port-only (SPEC-mission-save.md): the battle's, its music playing on.
    if (InBattle())
    {
        if (const std::optional<MCSaves::MCWritten> refused =
                MCSaves::Game().BeginWriteMission(name, MCMissionSave::Take(), MCSaves::MCThen::Look);
            refused.has_value())
        {
            ShowWritten(name, *refused);
            return;
        }

        _Writing = name;
        return;
    }

    SoundSystem()->StopDigitalMusic();

    // Port-only (Redux HD): the campaign packed now, the disk's work (the flushes, the rename, the folder looked at
    // again: 10-40 ms on the Mac, more on Windows when another program holds the old file) off the game's thread, its
    // result said once it's done (OnFrame).
    if (const std::optional<MCSaves::MCWritten> refused = MCSaves::Game().BeginWrite(name); refused.has_value())
    {
        ShowWritten(name, *refused);
        return;
    }

    _Writing = name;
}

void MCSavesScreen::OnFrame()
{
    // The picked save's map, once made (ShowPick dropped any read for a pick since), let go once its draw has it.
    _Map.Frame(*this);
    PlaceForce();

    if (!_Writing.has_value())
    {
        // Over a battle: the look its opening began taken in, the pick kept.
        if (InBattle() && Shown())
        {
            MCSaves::Game().Update();

            if (MCSaves::Game().Revision() != _Revision)
            {
                // LOAD GAME's newest is the newest there is now, unless another was picked.
                const bool keeps = _Saving || _Picked > 0;
                Fill(keeps ? PickedSave() : std::nullopt, keeps ? PickedPackage() : std::nullopt);
            }
        }

        return;
    }

    if (const std::optional<MCSaves::MCWritten> written = MCSaves::Game().WriteEnded(); written.has_value())
    {
        const std::string name = *std::exchange(_Writing, std::nullopt);
        ShowWritten(name, *written);
    }
}

bool MCSavesScreen::OnRawKey(const SDL_KeyboardEvent& /*key*/)
{
    return Writing();
}

void MCSavesScreen::ShowWritten(const std::string& name, MCSaves::MCWritten written)
{
    if (!InBattle())
    {
        SoundSystem()->PlayDigitalMusic(LogisticsMusic, true);
    }

    if (written == MCSaves::MCWritten::Saved)
    {
        Fill(name, MCFanCampaign::InPlayId());
        Say(MCSavesDialog::MCSay{.Question = std::string(MCSavesMenu::SavedText),
                                 .Answer = "OK",
                                 .Answered = InBattle() ? Back : std::function<void()>(BackToCampaign),
                                 .ClosesAfter = MCSavesMenu::SavedSeconds});
        return;
    }

    Fill(PickedSave(), PickedPackage());
    Say(MCSavesDialog::MCSay{.Question = std::string(MCSavesMenu::FailedText(written)), .Answer = "OK"});
}

void MCSavesScreen::BackToCampaign()
{
    MCScreenFlow::Change(
        "saved",
        []
        {
            if (const MCOptionalRef<MCSavesScreen> screen = MCSavesMenu::Screen(); screen.has_value())
            {
                screen->get().Hide();
            }

            // The campaign's screens on the tab left (the old save screen's way back, whose 1998 PURCHASING and 'MECH
            // BAY are the remade campaign's tabs).
            MCCampaignMenu::ComeBack();
            GlobalLog()->SetUpBriefingScreen();
            SoundSystem()->PlayDigitalMusic(LogisticsMusic, true);
        },
        MCCampaignMenu::Ahead());
}

void MCSavesScreen::OnHide()
{
    _Map.Drop();
}

void MCSavesScreen::OnDestroy()
{
    _Map.Drop();

    if (const std::shared_ptr<MCSavesDialog> dialog = _Dialog.Lock(); dialog != nullptr)
    {
        dialog->Close();
    }

    _Model.reset();
    MCRmlScreen::OnDestroy();
}

// MCSavesMenu

std::string_view MCSavesMenu::FailedText(MCSaves::MCWritten written)
{
    switch (written)
    {
        case MCSaves::MCWritten::BadName:
            return NameRefusedText;
        case MCSaves::MCWritten::DiskFull:
            return DiskFullText;
        case MCSaves::MCWritten::Saved:
        case MCSaves::MCWritten::Failed:
            break;
    }

    return SaveFailedText;
}

MCScreenFlow::MCScreenKind MCSavesMenu::Kind(MCSavesScreen::MCMode mode)
{
    using MCMode = MCSavesScreen::MCMode;
    // Kept (its document read once): each opening fills it again from the saves as they are (saves.fill).
    MCScreenFlow::MCScreenKind kind =
        MCRmlFlow::Kind(mode == MCMode::Load ? "load" : "save", SharedScreen, MCRmlFlow::MCKeep::Kept);
    kind.Prepare = [made = std::move(kind.Prepare), mode]
    {
        // Read (first time), then filled for this opening and its data shown, then laid out and recorded; nothing when
        // it can't be read.
        std::vector<MCScreenChange::MCPiece> pieces = made();
        const auto fill = [mode]
        {
            if (const MCOptionalRef<MCSavesScreen> screen = Screen();
                screen.has_value() && screen->get().Error().empty())
            {
                MCSavesScreen& saves = screen->get();
                saves.Back = [] { MCScreenFlow::Back(); };
                saves.SetUp(mode, mode == MCMode::Save ? MCSavesScreen::MCOn{.Campaign = PlayedCampaign(),
                                                                             .Package = MCFanCampaign::InPlayId()}
                                                       : std::exchange(NextLoad, {}));
                saves.Layer().Context().Update();
            }
        };

        return MCSavesMenu::FillAfterLook(std::move(pieces), "saves.fill", fill);
    };

    // The one screen shows both: the kind shows while it does in its mode.
    kind.Shows = [mode]
    {
        const MCOptionalRef<MCSavesScreen> screen = Screen();
        return screen.has_value() && screen->get().Shown() && screen->get().Mode() == mode;
    };

    kind.GivesWay = true;
    return kind;
}

std::vector<MCScreenChange::MCPiece> MCSavesMenu::FillAfterLook(std::vector<MCScreenChange::MCPiece> pieces,
                                                                std::string_view part, std::function<void()> fill)
{
    if (pieces.empty())
    {
        return pieces;
    }

    // Port-only (Redux HD): the saves looked at again off the game's thread from the change's start, the fill waiting
    // for the look.
    const auto looked = []
    {
        MCSaves::Game().Update();
        return !MCSaves::Game().Looking();
    };

    return FillAfter(std::move(pieces), part, std::move(fill),
                     MCScreenChange::MCPiece{.Part = "saves.look", .Run = [] { MCSaves::Game().Look(); }},
                     MCScreenChange::MCPiece{.Part = "saves.looked", .Until = looked});
}

std::vector<MCScreenChange::MCPiece> MCSavesMenu::FillAfter(std::vector<MCScreenChange::MCPiece> pieces,
                                                            std::string_view part, std::function<void()> fill,
                                                            MCScreenChange::MCPiece look,
                                                            MCScreenChange::MCPiece looked)
{
    if (pieces.empty())
    {
        return pieces;
    }

    const auto read = std::ranges::find(pieces, ReadPart, &MCScreenChange::MCPiece::Part);
    const auto at = pieces.insert(read != pieces.end() ? read + 1 : pieces.begin(),
                                  MCScreenChange::MCPiece{.Part = part, .Run = std::move(fill)});
    pieces.insert(at, std::move(looked));
    pieces.insert(pieces.begin(), std::move(look));
    return pieces;
}

void MCSavesMenu::OpenLoad(std::optional<MCSaves::MCCampaign> campaign, std::optional<std::string> package)
{
    OpenLoadOn({.Campaign = campaign, .Package = std::move(package)});
}

void MCSavesMenu::OpenLoadSolo(std::string_view solo, const std::optional<std::string>& package)
{
    OpenLoadOn({.Package = package, .Solo = std::string(solo)});
}

MCOptionalRef<MCSavesScreen> MCSavesMenu::Screen()
{
    const std::shared_ptr<MCSavesScreen> screen = TheScreen().Lock();
    return screen != nullptr && !screen->WasDestroyed() ? MCOptionalRef<MCSavesScreen>(*screen) : std::nullopt;
}
