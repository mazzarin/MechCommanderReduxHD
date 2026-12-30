#include "stdafx.h"
#include "logistics/MCSteamDeckSetup.h"

#include "gui/MCScreenChange.h"
#include "logistics/MCReportsNotice.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "ui/MCRmlDialog.h"

#include <utility>

MCSteamDeckControls GSteamDeckControls = MCPrefsDefaults::SteamDeckControls;

namespace
{
    using MCSteamDeckSetup::MCDone;
    using MCSteamDeckSetup::MCSystem;

    std::optional<MCSystem> System;
    /// <summary>Whether this run has asked, and whether it has put back what an update changed.</summary>
    bool Asked = false;
    bool Renewed = false;
    /// <summary>What the last answer did, said once the main menu is free.</summary>
    std::optional<std::string> ToSay;

    /// <summary>What's said once they're turned on or off.</summary>
    std::string_view TextFor(bool on, MCDone done)
    {
        if (!on)
        {
            return MCSteamDeckSetup::OffText;
        }

        switch (done)
        {
            case MCDone::PlayersOwn:
                return MCSteamDeckSetup::PlayersOwnText;
            case MCDone::NotAdded:
                return MCSteamDeckSetup::NotAddedText;
            case MCDone::Set:
                break;
        }

        return MCSteamDeckSetup::OnText;
    }

    /// <summary>
    /// The controls turned to <see cref="GSteamDeckControls"/>, and what's to be said of it. When that fails they're as
    /// <paramref name="before"/>: Preferences tries again.
    /// </summary>
    void Turn(MCSteamDeckControls before)
    {
        const bool on = SteamDeckControlsOn();
        const std::expected<MCDone, std::string> done = System->Turn(on);

        if (!done)
        {
            GSteamDeckControls = before;
            ToSay = std::format(MCSteamDeckSetup::FailedFormat, done.error());
            return;
        }

        GSteamDeckControls = on ? MCSteamDeckControls::JustOn : MCSteamDeckControls::Off;
        ToSay = TextFor(on, *done);
        // What's in Steam is as it should be: nothing to put back this run.
        Renewed = true;
    }

    void Answer(MCSteamDeckControls answer)
    {
        GSteamDeckControls = answer;

        // NOT NOW leaves Steam as it is, with nothing to say.
        if (answer == MCSteamDeckControls::On)
        {
            Turn(MCSteamDeckControls::Off);
        }

        SavePrefs();
    }
}

bool SteamDeckControlsOn(MCSteamDeckControls controls)
{
    return controls == MCSteamDeckControls::On || controls == MCSteamDeckControls::JustOn;
}

void MCSteamDeckSetup::SetSystem(std::optional<MCSystem> system)
{
    System = std::move(system);
    Asked = false;
    Renewed = false;
    ToSay.reset();
}

bool MCSteamDeckSetup::Available()
{
    return System.has_value();
}

void MCSteamDeckSetup::Frame()
{
    if (!Available() || !NoticeScreenFree() || MCScreenChange::Running())
    {
        return;
    }

    if (ToSay.has_value())
    {
        MCRmlDialogs::Show(
            {.Eyebrow = std::string(Eyebrow), .Text = *std::exchange(ToSay, std::nullopt), .UntilAnswered = true});
        return;
    }

    if (SteamDeckControlsOn() && !std::exchange(Renewed, true))
    {
        if (const bool justOn = GSteamDeckControls == MCSteamDeckControls::JustOn; System->Renew(justOn) && justOn)
        {
            GSteamDeckControls = MCSteamDeckControls::On;
            SavePrefs();
        }

        return;
    }

    if (GSteamDeckControls != MCSteamDeckControls::NotAsked || std::exchange(Asked, true))
    {
        return;
    }

    // Kept once it's answered: one that a match's start takes away is asked again on the next run.
    MCRmlDialogs::Show({.Eyebrow = std::string(Eyebrow),
                        .Heading = std::string(Heading),
                        .Text = std::string(System->InSteam ? ControlsText : AddText),
                        .Main = std::string(SetUpWord),
                        .Other = std::string(NotNowWord),
                        .OnMain = [] { Answer(MCSteamDeckControls::On); },
                        .OnOther = [] { Answer(MCSteamDeckControls::Off); },
                        .UntilAnswered = true});
}

void MCSteamDeckSetup::Chosen(MCSteamDeckControls before)
{
    if (Available())
    {
        Turn(before);
    }
}
