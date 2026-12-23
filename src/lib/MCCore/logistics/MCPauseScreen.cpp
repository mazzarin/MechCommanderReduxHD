#include "stdafx.h"
#include "logistics/MCPauseScreen.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "iface/MCTouchpadNotice.h"
#include "main/MCPreviewMap.h"
#include "ui/MCRmlFlow.h"
#include "mission/MCCoopMission.h"
#include "mission/MCMission.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCInput.h"
#include "save/MCMissionSave.h"
#include "save/MCQuickSave.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

namespace
{
    using MCSettingsModel::MCQuick;
    using MCSettingsModel::MCSetting;
    using Rml::StringUtilities::EncodeRml;

    constexpr const char* PauseDocument = "pause.rml";

    /// <summary>The document's places (ui/pause.rml).</summary>
    constexpr const char* NameId = "name";
    constexpr const char* QuickId = "quick";
    constexpr const char* ResumeId = "resume";
    constexpr const char* AllId = "all";
    constexpr const char* LeaveId = "leave";
    constexpr const char* SaveId = "save";
    constexpr const char* LoadId = "load";
    constexpr const char* HiddenClass = "hidden";
    constexpr const char* OffClass = "off";

    /// <summary>The window's name and its way out: single player's, then multiplayer's (the battle goes on).</summary>
    constexpr std::string_view PausedName = "Paused";
    constexpr std::string_view MenuName = "Menu";
    constexpr std::string_view AbortWord = "Abort mission";
    constexpr std::string_view LeaveWord = "Leave match";

    /// <summary>LEAVE MATCH's question (1998's "EXIT MULTIPLAYER?" box) and its act.</summary>
    constexpr std::string_view ExitQuestion = "Exit multiplayer?";
    constexpr std::string_view ExitWord = "Exit";
    /// <summary>Port-only (Redux HD): single player's ABORT MISSION's question (a co-op host's is MCCoopMission's), and both's act.</summary>
    constexpr std::string_view AbortQuestion = "Abort the mission?";
    constexpr std::string_view AbortAct = "Abort";

    /// <summary>The result a player who leaves a match gets (1998's: gui/MCGuiInput.cpp's Enter while asked).</summary>
    constexpr uint32_t LeftMatchResult = 3;

    /// <summary>
    /// The mission's pause (the mission's layer owns it): read under its loading bar, or made as it first opened; kept,
    /// hidden between its opens, until the mission ends.
    /// </summary>
    MCGuiHandle<MCPauseScreen> ThePause;

    /// <summary>A pause made on <paramref name="menus"/>' mission layer, hidden, its Back RESUME.</summary>
    MCGuiHandle<MCPauseScreen> MakePause(MCRmlMenus& menus, bool multiplayer)
    {
        return menus.Mission().CreateChild<MCPauseScreen>([](MCPauseScreen& made)
                                                          { made.Back = [&made] { made.Resume(); }; }, multiplayer);
    }

    /// <summary>
    /// The mission's pause: read under its loading bar or kept from its last open, or made now where there's none (a
    /// mission no load started: the tests').
    /// </summary>
    std::shared_ptr<MCPauseScreen> KeptPause(bool multiplayer)
    {
        std::shared_ptr<MCPauseScreen> pause = ThePause.Lock();

        if (pause == nullptr || pause->ForMultiplayer() != multiplayer)
        {
            if (pause != nullptr)
            {
                pause->Close();
            }

            ThePause = MakePause(MCRmlFlow::Menus(), multiplayer);
            pause = ThePause.Lock();
        }

        // Port-only (stage 9): no 1998 pause in its place.
        if (pause == nullptr)
        {
            MCRmlFlow::Broken(std::format("the pause {} can't be made", PauseDocument));
        }

        return pause;
    }

    /// <summary>What takes the keys and the mouse from the battle: what it had held down is let go, or it would act on after.</summary>
    void LetGoOfHeld()
    {
        MCInput::LetGoOfKeys();

        if (const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface(); tactical != nullptr)
        {
            tactical->ReleaseHeldKeys();
        }
    }

    std::string_view QuickGroup(MCQuick quick)
    {
        switch (quick)
        {
            case MCQuick::View:
                return "View";
            case MCQuick::Sound:
                return "Sound";
            case MCQuick::None:
                break;
        }

        return {};
    }

    /// <summary>
    /// <paramref name="screen"/>'s document read, styled and laid out now, under the loading bar; whether it could be: one
    /// that can't is made again as it's opened, which stops the game (logged as <paramref name="what"/>).
    /// </summary>
    bool MadeReady(MCRmlScreen& screen, const char* what)
    {
        for (const MCScreenChange::MCPiece& piece : screen.Prepare())
        {
            piece.Run();
        }

        if (!screen.Error().empty())
        {
            SDL_Log("Menus: %s can't be read ahead: %s", what, screen.Error().c_str());
            screen.Close();
            return false;
        }

        return true;
    }

    void SetWords(Rml::ElementDocument& document, const char* id, std::string_view words)
    {
        if (Rml::Element* element = document.GetElementById(id); element != nullptr)
        {
            element->SetInnerRML(EncodeRml(std::string(words)));
        }
    }
}

MCPauseScreen::MCPauseScreen(bool multiplayer) : MCSettingsScreen(true), _Multiplayer(multiplayer)
{
    SetDocument(PauseDocument);
    Keys = {{"Esc", "Resume"}};
}

void MCPauseScreen::ReadFilesAhead()
{
    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
    {
        menus->get().Files().ReadAhead(PauseDocument);
        MCPrefsScreen::ReadFilesAhead();
        MCSavesScreen::ReadFilesAhead();
    }
}

void MCPauseScreen::ReadAhead()
{
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    if (!menus.has_value())
    {
        return;
    }

    // A pause left from a mission before (one that ended without MissionEnding: a test's) goes first.
    if (const std::shared_ptr<MCPauseScreen> left = ThePause.Lock(); left != nullptr)
    {
        left->Close();
    }

    ThePause = MakePause(menus->get(), MultiPlayer() != nullptr);
    const std::shared_ptr<MCPauseScreen> pause = ThePause.Lock();

    if (pause == nullptr)
    {
        SDL_Log("Menus: the pause %s couldn't be made ahead", PauseDocument);
        return;
    }

    // Under the loading bar: its pictures made on the menus' readers meanwhile.
    if (!MadeReady(*pause, "the pause"))
    {
        ThePause.reset();
        return;
    }

    pause->ReadPreferencesAhead();
    pause->ReadSavesAhead();
}

void MCPauseScreen::ReadPreferencesAhead()
{
    _Prefs = MakePreferences();
    const std::shared_ptr<MCPrefsScreen> prefs = _Prefs.Lock();

    if (prefs == nullptr)
    {
        SDL_Log("Menus: Preferences over the battlefield couldn't be made ahead");
        return;
    }

    if (!MadeReady(*prefs, "Preferences over the battlefield"))
    {
        _Prefs.reset();
    }
}

void MCPauseScreen::ReadSavesAhead()
{
    if (_Multiplayer)
    {
        return;
    }

    _Saves = MakeSaves();
    const std::shared_ptr<MCSavesScreen> saves = _Saves.Lock();

    if (saves == nullptr)
    {
        SDL_Log("Menus: the saves over the battlefield couldn't be made ahead");
        return;
    }

    if (!MadeReady(*saves, "the saves over the battlefield"))
    {
        _Saves.reset();
        return;
    }

    saves->ReadDialogAhead();
}

MCGuiHandle<MCSavesScreen> MCPauseScreen::MakeSaves()
{
    const std::weak_ptr<MCPauseScreen> self = std::static_pointer_cast<MCPauseScreen>(shared_from_this());
    return Layer().CreateChild<MCSavesScreen>(
        [self](MCSavesScreen& made)
        {
            made.Back = [self]
            {
                if (const std::shared_ptr<MCPauseScreen> pause = self.lock(); pause != nullptr)
                {
                    pause->SavesClosed();
                }
            };
        },
        MCSavesScreen::MCPlace::Battle);
}

void MCPauseScreen::OpenSaves(MCSavesScreen::MCMode mode)
{
    std::shared_ptr<MCSavesScreen> saves = _Saves.Lock();

    if (saves != nullptr && saves->Shown())
    {
        return;
    }

    // Read under the mission's loading bar, or made now where there's none (a mission no load started: the tests').
    if (saves == nullptr)
    {
        _Saves = MakeSaves();
        saves = _Saves.Lock();
    }

    if (saves == nullptr)
    {
        MCRmlFlow::Broken("the saves over the battlefield can't be made");
    }

    saves->SetUpInBattle(mode);

    if (const std::expected<void, std::string> opened = saves->Open(); !opened)
    {
        MCRmlFlow::Broken(std::format("the saves over the battlefield can't open: {}", opened.error()));
    }

    Hide();
}

void MCPauseScreen::SavesClosed()
{
    if (const std::shared_ptr<MCSavesScreen> saves = _Saves.Lock(); saves != nullptr)
    {
        saves->Hide();
    }

    Show();
}

void MCPauseScreen::SetSaves()
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return;
    }

    for (const char* id : {SaveId, LoadId})
    {
        if (Rml::Element* button = document->get().GetElementById(id); button != nullptr)
        {
            button->SetClass(HiddenClass, _Multiplayer);
            button->SetClass(OffClass, id == SaveId && !MCMissionSave::CanSave());
        }
    }
}

MCGuiHandle<MCPrefsScreen> MCPauseScreen::MakePreferences()
{
    const std::weak_ptr<MCPauseScreen> self = std::static_pointer_cast<MCPauseScreen>(shared_from_this());
    return Layer().CreateChild<MCPrefsScreen>(
        [self](MCPrefsScreen& made)
        {
            // CANCEL and Escape put back what it opened with; ACCEPT keeps it (PREFS.CFG written): the pause again.
            made.Back = [self, &made]
            {
                made.Leave();

                if (const std::shared_ptr<MCPauseScreen> pause = self.lock(); pause != nullptr)
                {
                    pause->PreferencesClosed();
                }
            };

            made.Accepted = [self]
            {
                if (const std::shared_ptr<MCPauseScreen> pause = self.lock(); pause != nullptr)
                {
                    pause->PreferencesClosed();
                }
            };
        },
        MCPrefsScreen::MCPlace::Mission);
}

void MCPauseScreen::OpenOverMission()
{
    if (Shows())
    {
        return;
    }

    const bool multiplayer = MultiPlayer() != nullptr;
    const std::shared_ptr<MCPauseScreen> pause = KeptPause(multiplayer);
    MCSettingsModel::Opened(true);

    if (const std::expected<void, std::string> opened = pause->Open(); !opened)
    {
        MCRmlFlow::Broken(std::format("the pause {} can't open: {}", PauseDocument, opened.error()));
    }

    pause->_Open = true;
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): a co-op mission's host pauses
    // it for everyone, once every game has loaded it; till then its MENU, the battle playing on.
    pause->_CoopPause = multiplayer && MCCoopMission::CanPause();
    pause->ShowWords();

    LetGoOfHeld();

    // Single player: the mission waits behind it (1998's pause); a match plays on; a co-op host's mission waits on
    // every game.
    if (pause->_CoopPause)
    {
        MCCoopMission::HostPause(true);
        pause->_Paused = true;
    }
    else if (!multiplayer)
    {
        GamePaused = true;
        pause->_Paused = true;
    }
}

bool MCPauseScreen::Shows()
{
    const std::shared_ptr<MCPauseScreen> pause = ThePause.Lock();
    return pause != nullptr && (pause->_Open || pause->_Question.Lock() != nullptr);
}

bool MCPauseScreen::KeyBoxShows()
{
    // Port-only: the pause menu's own veil and name stand for it while it shows, and the touchpad notice says why the
    // battle waits (iface/MCTouchpadNotice.h). Port-only (Redux HD): a map's preview is paused to be looked at
    // (main/MCPreviewMap.h); a co-op guest's mission paused by its host shows its banner (mission/MCCoopMission.h); a
    // battle stands still as the screen goes dark for a load, and under a dialog.
    return GamePaused && !Shows() && !MCTouchpadNotice::Shows() && !MCPreviewMap::Running() &&
           !MCCoopMission::PausedByHost() && !MCScreenChange::Running() && !MCRmlDialogs::Shown();
}

void MCPauseScreen::AskFromKeyBox()
{
    const std::shared_ptr<MCPauseScreen> pause = KeptPause(MultiPlayer() != nullptr);
    MCQuickSave::LetGoOfHeldKeys();

    // The mouse's buttons too, but for a support being aimed, which CANCEL hands back: its click let go here would call
    // it under the question.
    const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface();

    if (tactical == nullptr || std::ranges::none_of(MCBattleModel::SupportCommands, [&tactical](int32_t support)
                                                    { return tactical->HoldsSupport(support); }))
    {
        MCInput::LetGoOfKeys();
    }

    pause->AskToLeave();
}

void MCPauseScreen::MissionEnding()
{
    // Its changes kept, and what is open over it closed, as it goes (OnDestroy).
    if (const std::shared_ptr<MCPauseScreen> pause = ThePause.Lock(); pause != nullptr)
    {
        pause->Close();
    }

    ThePause.reset();
}

void MCPauseScreen::ShowWords()
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return;
    }

    const bool paused = !_Multiplayer || _CoopPause;
    SetWords(document->get(), NameId, paused ? PausedName : MenuName);
    SetWords(document->get(), LeaveId, paused ? AbortWord : LeaveWord);
}

void MCPauseScreen::OnLoaded(Rml::ElementDocument& document)
{
    ShowWords();

    std::string rows;
    MCQuick group = MCQuick::None;
    bool first = true;

    for (const MCQuick quick : {MCQuick::View, MCQuick::Sound})
    {
        for (const MCSetting& setting : MCSettingsModel::All())
        {
            if (setting.Quick != quick)
            {
                continue;
            }

            if (quick != group)
            {
                rows +=
                    std::format("<div class=\"group eyebrow{}\">{}</div>", first ? " first" : "", QuickGroup(quick));
                group = quick;
                first = false;
            }

            rows += RowRml(setting, true);
        }
    }

    if (Rml::Element* quick = document.GetElementById(QuickId); quick != nullptr)
    {
        quick->SetInnerRML(rows);
    }

    for (const MCQuick quick : {MCQuick::View, MCQuick::Sound})
    {
        for (const MCSetting& setting : MCSettingsModel::All())
        {
            if (setting.Quick == quick)
            {
                ListenToRow(setting);
            }
        }
    }

    OnClick(ResumeId, [this] { Resume(); });
    OnClick(AllId, [this] { AllPreferences(); });
    OnClick(SaveId,
            [this]
            {
                if (MCMissionSave::CanSave())
                {
                    OpenSaves(MCSavesScreen::MCMode::Save);
                }
            });
    OnClick(LoadId, [this] { OpenSaves(MCSavesScreen::MCMode::Load); });
    OnClick(LeaveId, [this] { AskToLeave(); });
    Refresh();
}

void MCPauseScreen::AskToLeave()
{
    // Port-only (Redux HD): a map's preview is nobody's play, so there is nothing to lose by leaving it.
    if (MCPreviewMap::Running())
    {
        LeaveMission();
        return;
    }

    // Port-only (Redux HD): single player's ABORT MISSION asks too (the user, 23 Dec: "yes"): all since the last save
    // goes with it, and 1998's asked nothing. A co-op host's asks whether to end the mission for everyone.
    const std::string question = _CoopPause     ? MCCoopMission::EndEarlyQuestion()
                                 : _Multiplayer ? std::string(ExitQuestion)
                                                : std::string(AbortQuestion);
    const bool aborts = _CoopPause || !_Multiplayer;
    const std::weak_ptr<MCPauseScreen> self = std::static_pointer_cast<MCPauseScreen>(shared_from_this());
    _Question =
        MCQuestionWindow::Ask(*this, question, std::string(aborts ? AbortAct : ExitWord),
                              [self]
                              {
                                  if (const std::shared_ptr<MCPauseScreen> pause = self.lock(); pause != nullptr)
                                  {
                                      pause->LeaveMission();
                                  }
                              },
                              {});
}

void MCPauseScreen::OnShow()
{
    // Kept between opens: each show (and its return from Preferences) on the settings as they are now.
    ShowWords();
    SetSaves();
    Refresh();
}

void MCPauseScreen::Resume()
{
    // The mission's end in a match can come while Preferences is open over it: its changes aren't kept.
    CloseOver();
    Keep();
    Unpause();
    _Open = false;
    Hide();
}

bool MCPauseScreen::OnRawKey(const SDL_KeyboardEvent& key)
{
    return MCQuickSave::TakeKey(key);
}

void MCPauseScreen::Keep()
{
    if (std::exchange(_Changed, false))
    {
        MCSettingsModel::Keep();
    }
}

void MCPauseScreen::Unpause()
{
    if (!std::exchange(_Paused, false))
    {
        return;
    }

    if (_CoopPause)
    {
        MCCoopMission::HostPause(false);
    }
    else
    {
        GamePaused = false;
    }
}

void MCPauseScreen::CloseOver()
{
    // Kept, hidden, for the next ALL PREFERENCES (OnDestroy closes it).
    if (const std::shared_ptr<MCPrefsScreen> prefs = _Prefs.Lock(); prefs != nullptr)
    {
        prefs->Leave();
        prefs->Hide();
    }

    if (const std::shared_ptr<MCSavesScreen> saves = _Saves.Lock(); saves != nullptr)
    {
        saves->CloseOver();
        saves->Hide();
    }

    if (const std::shared_ptr<MCQuestionWindow> question = _Question.Lock(); question != nullptr)
    {
        question->Close();
    }
}

void MCPauseScreen::AllPreferences()
{
    std::shared_ptr<MCPrefsScreen> prefs = _Prefs.Lock();

    if (prefs != nullptr && prefs->Shown())
    {
        return;
    }

    // The mission's, read under its loading bar or kept from its last open; made now where there's none (a mission
    // no load started: the tests').
    if (prefs == nullptr)
    {
        _Prefs = MakePreferences();
        prefs = _Prefs.Lock();
    }

    // Port-only (stage 9): no 1998 preferences in its place.
    if (prefs == nullptr)
    {
        MCRmlFlow::Broken("Preferences over the battlefield can't be made");
    }

    prefs->Begin();

    if (const std::expected<void, std::string> opened = prefs->Open(); !opened)
    {
        MCRmlFlow::Broken(std::format("Preferences over the battlefield can't open: {}", opened.error()));
    }

    Hide();
}

void MCPauseScreen::PreferencesClosed()
{
    if (const std::shared_ptr<MCPrefsScreen> prefs = _Prefs.Lock(); prefs != nullptr)
    {
        prefs->Hide();
    }

    Show();
    Refresh();
}

void MCPauseScreen::LeaveMission()
{
    Keep();

    // Port-only (Redux HD): a co-op host's abort ends the mission for everyone, its pause let go on every game; the host
    // stays in the session for the results, as every guest does.
    if (_CoopPause)
    {
        _Paused = false;
        MCCoopMission::EndEarly();
        Close();
        return;
    }

    const std::shared_ptr<MCMission> mission = Mission();

    if (mission != nullptr)
    {
        // 1998's Enter while paused (or asked): the mission ends as a loss with no points, its results shown.
        mission->EndScenarioRequested = -1;

        if (_Multiplayer)
        {
            ScenarioResult = LeftMatchResult;
        }
    }

    GamePaused = false;
    Close();
}

void MCPauseScreen::OnDestroy()
{
    // The mission's end takes it down too: the battle isn't left paused; Preferences and the saves' screen kept for it go with it.
    CloseOver();

    if (const std::shared_ptr<MCPrefsScreen> prefs = _Prefs.Lock(); prefs != nullptr)
    {
        prefs->Close();
    }

    _Prefs.reset();

    if (const std::shared_ptr<MCSavesScreen> saves = _Saves.Lock(); saves != nullptr)
    {
        saves->Close();
    }

    _Saves.reset();
    Keep();
    Unpause();
    _Open = false;
    MCSettingsScreen::OnDestroy();
}
