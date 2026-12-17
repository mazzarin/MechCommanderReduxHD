#include "stdafx.h"
#include "save/MCQuickSave.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleNotice.h"
#include "iface/MCKeyBindings.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "main/MCFanCampaign.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCInput.h"
#include "save/MCMissionSave.h"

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

    const std::optional<std::string> name = MCSaves::InQuickSlot(slot);

    if (!name.has_value())
    {
        MCBattleNotice::Say(NothingText);
        return;
    }

    MCMissionSave::Play(*name, MCFanCampaign::InPlayId(), MCMissionSave::MCComesIn::PlayingOn);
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
