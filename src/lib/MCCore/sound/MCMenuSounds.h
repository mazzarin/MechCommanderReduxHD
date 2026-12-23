#pragma once

#include <cstdint>

/// <summary>
/// 1998's sounds as the menus play them, by what each is for: the interface's (PlayLogSound), Betty's lines
/// (MCSoundSystem::PlayBettySample) and a MechWarrior's (PlayPilotSpeech). Both looks'.
/// </summary>
namespace MCMenuSounds
{
    /// <summary>A thing picked up, or worked on (REPAIR ALL).</summary>
    inline constexpr uint32_t PickedUpSound = 0x35;
    /// <summary>A thing put down, a window opened or closed.</summary>
    inline constexpr uint32_t PlacedSound = 0x34;
    /// <summary>A put-down refused, the units' limit, a click on something off.</summary>
    inline constexpr uint32_t RefusedSound = 0x33;
    /// <summary>A tab, a page's button, the slide between pages, MAIN MENU.</summary>
    inline constexpr uint32_t TabSound = 0x36;
    /// <summary>A button's press: the purchase window's arrows, a store 'Mech's variant.</summary>
    inline constexpr uint32_t ClickSound = 0x0f;
    /// <summary>MODERN's refusal (MCRmlKit::Refuse).</summary>
    inline constexpr uint32_t NotReadySound = 0x46;
    /// <summary>BEGIN MISSION, the mission starting.</summary>
    inline constexpr uint32_t BeginSound = 0x3a;

    /// <summary>Betty: a unit too heavy for the drop, BEGIN MISSION refused, an operation with no video.</summary>
    inline constexpr uint32_t TooHeavyBetty = 0;
    inline constexpr uint32_t BeginRefusedBetty = 0x1b;
    inline constexpr uint32_t IncomingBetty = 0x1a;

    /// <summary>A MechWarrior: picked up (CLASSIC's), and boarding or leaving a 'Mech, hired or dismissed.</summary>
    inline constexpr int32_t PilotPickedSpeech = 10;
    inline constexpr int32_t PilotSpeech = 2;
}
