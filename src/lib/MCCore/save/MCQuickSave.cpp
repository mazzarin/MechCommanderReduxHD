#include "stdafx.h"
#include "save/MCQuickSave.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleNotice.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCTacticalInterface.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "main/MCFanCampaign.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCInput.h"
#include "save/MCMissionLaunch.h"
#include "save/MCMissionSave.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"

namespace
{
    /// <summary>Whether a quick save is being written, and whether another was asked for meanwhile.</summary>
    bool Writing = false;
    bool Again = false;
    /// <summary>Whether the last one asked for wasn't kept.</summary>
    bool Failed = false;

    MCOptionalRef<const MCMissionLaunch> Launch()
    {
        return MultiPlayer() == nullptr && Mission() != nullptr ? Mission()->Launch() : std::nullopt;
    }

    /// <summary>
    /// The keyboard's keys held let go, the platform's and the battle's: their release goes elsewhere (the load's fade, a
    /// question), never to the battle, and a scroll key would scroll on after. Not the mouse's buttons: the battle takes
    /// one let go here as its click's end, and a refusal or CANCEL hands the battle back (a strike aimed went off under
    /// the words); a load's own lets them go behind its fade.
    /// </summary>
    void LetGoOfHeldKeys()
    {
        MCInput::LetGoOfKeyboard();

        if (const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface(); tactical != nullptr)
        {
            tactical->ReleaseHeldKeys();
        }
    }
}

auto MCQuickSave::Slot() -> std::string
{
    const MCOptionalRef<const MCMissionLaunch> launch = Launch();
    return launch.has_value()
               ? MCSaves::QuickName(static_cast<MCSaves::MCCampaign>(launch->get().Planet), launch->get().SoloFile)
               : std::string();
}

auto MCQuickSave::Save() -> void
{
    if (MCScreenChange::Running())
    {
        return;
    }

    if (!MCMissionSave::CanSave())
    {
        if (MultiPlayer() == nullptr && !Launch().has_value())
        {
            MCBattleNotice::Say(NotThisText);
        }

        return;
    }

    if (Writing)
    {
        Again = true;
        return;
    }

    const std::optional<MCSaves::MCWritten> refused =
        MCSaves::Game().BeginWriteQuick(Slot(), MCMissionSave::Take(MCMissionSave::MCMadeBy::QuickSave));
    Writing = !refused.has_value();
    Failed = refused.has_value();

    if (refused.has_value())
    {
        MCBattleNotice::Say(MCSavesMenu::FailedText(*refused));
    }
}

auto MCQuickSave::Tend() -> void
{
    if (!Writing)
    {
        return;
    }

    const std::optional<MCSaves::MCWritten> written = MCSaves::Game().WriteEnded(MCSaves::MCThen::Nothing);

    if (!written.has_value())
    {
        return;
    }

    Writing = false;
    Failed = *written != MCSaves::MCWritten::Saved;

    // The mission may have ended meanwhile: the save stands, with no battlefield to say so on.
    if (MCBattleNotice::Made() != nullptr)
    {
        MCBattleNotice::Say(*written == MCSaves::MCWritten::Saved ? SavedText : MCSavesMenu::FailedText(*written));
    }

    if (std::exchange(Again, false))
    {
        Save();
    }
}

auto MCQuickSave::Finish() -> bool
{
    if (!Writing)
    {
        return true;
    }

    while (Writing)
    {
        MCSaves::Game().TakeLook();
        Tend();
    }

    return !Failed;
}

auto MCQuickSave::MadeIn(const MCSaves::MCSettings& settings, const MCMissionLaunch& launch) -> bool
{
    return settings.InMission.has_value() && settings.InMission->Scenario == launch.Scenario &&
           settings.InMission->Solo == launch.SoloFile && settings.MissionNumber == launch.Mission;
}

auto MCQuickSave::Load() -> void
{
    const std::string slot = Slot();

    if (slot.empty() || MCScreenChange::Running())
    {
        return;
    }

    // One being written is the one to load; not kept (said), the one before it isn't loaded in its place.
    if (!Finish())
    {
        return;
    }

    const std::optional<MCSaves::MCQuickSlotSave> quick = MCSaves::InQuickSlotSave(slot);

    if (!quick.has_value())
    {
        MCBattleNotice::Say(NothingText);
        return;
    }

    const MCSaves::MCSave& save = quick->Save;
    const MCOptionalRef<const MCMissionLaunch> launch = Launch();

    // Port-only (Redux HD 0.9.1): another mission's asks first, as the pause menu's LOAD does; this mission's loads at
    // once. A mission is its place in the campaign, not only its scenario: a campaign may list one twice (MadeIn).
    if (!launch.has_value() || MCQuickSave::MadeIn(quick->Settings, launch->get()))
    {
        // Port fix: the keys held let go first, as another mission's question does. A scroll key held into the load's
        // fade scrolled the view there (off a unit it followed), and one let go over a refusal scrolled on after it.
        LetGoOfHeldKeys();
        MCMissionSave::Play(save.Name, MCFanCampaign::InPlayId(), MCMissionSave::MCComesIn::PlayingOn);
        return;
    }

    // Asked already: pressed again, it stands as it is.
    if (MCRmlDialogs::Shown())
    {
        return;
    }

    // A battle already paused (its pause menu) stays so after. The keys held are let go, as under the pause menu.
    const bool pauses = !std::exchange(GamePaused, true);
    LetGoOfHeldKeys();

    const auto goOn = [pauses]
    {
        if (pauses)
        {
            GamePaused = false;
        }
    };

    MCRmlDialogs::Show({.Eyebrow = std::string(MCSavesMenu::QuickText),
                        .Heading = std::string(MCSavesMenu::LeaveQuestion),
                        .Text = std::format("{} {}", MCSavesMenu::WhatText(save), MCSavesMenu::WhenSentence(save)),
                        .Main = std::string(MCSavesMenu::LoadWord),
                        .Other = std::string(MCMenuScreens::CancelWord),
                        .OnMain =
                            [name = save.Name, goOn]
                        {
                            goOn();
                            MCMissionSave::Play(name, MCFanCampaign::InPlayId(), MCMissionSave::MCComesIn::PlayingOn);
                        },
                        .OnOther = goOn,
                        .Leaves = true},
                       MCRmlFlow::MCOn::Mission);
}

auto MCQuickSave::TakeKey(const SDL_KeyboardEvent& key) -> bool
{
    const uint32_t pressed = MCKeyBindings::FromKeyEvent(key);
    const MCKeyBindings::MCKeyTable& keys = MCKeyBindings::Player();
    const bool saves = pressed == keys[static_cast<size_t>(MCKeyCommand::QuickSave)];
    const bool loads = pressed == keys[static_cast<size_t>(MCKeyCommand::QuickLoad)];

    if (!saves && !loads)
    {
        return false;
    }

    // Once a press, not at a held key's repeats.
    if (key.down && !key.repeat)
    {
        if (saves)
        {
            Save();
        }
        else
        {
            Load();
        }
    }

    return true;
}
