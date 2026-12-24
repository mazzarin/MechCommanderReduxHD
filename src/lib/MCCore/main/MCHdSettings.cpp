#include "stdafx.h"
#include "main/MCHdSettings.h"
#include "ai/MCRefit.h"
#include "camera/MCCamera.h"
#include "engine/MCCraterManager.h"
#include "iface/MCInterfaceTypes.h"
#include "iface/MCJumpRing.h"
#include "iface/MCRangeRings.h"
#include "lib/MCFatal.h"
#include "lib/MCFitIniFile.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCLogistics.h"
#include "main/MCSystemConfig.h"
#include "main/MCTelemetry.h"
#include "object/MCGroupMoves.h"
#include "sound/MCHdAudio.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCMechStops.h"
#include "sprite/MCParticles.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCWeather.h"
#include "ui/MCMenusStyle.h"

namespace
{
    using MCHdSettings::MCSetting;
    using MCParticles::MCFleckStyle;

    constexpr std::array Settings = {
        // HDArt draws the HD art pack's frames where it has them (sprite/MCHdArt.h).
        MCSetting{.Key = "HDArt", .Value = GHdArt},
        // SmoothFont redraws the words of CLASSIC's menus and battle smooth over the HD art; off, they are 1998's pixels
        // (ui/MCRmlClassic.h's LetteringAt, MCVulkanRenderer::WholePixelScreen).
        MCSetting{.Key = "SmoothFont", .Value = GSmoothFont},
        // HDAudio plays the HD audio pack's music, effects and voices (sound/MCHdAudio.h).
        MCSetting{
            .Key = "HDAudio", .Value = GHdAudio, .Most = HdAudioOrchestral, .Boolean = false, .Personal = HdAudioOn},
        // HDLighting lights the world around shots, fires and explosions, at the mission's time of day or at dusk or
        // night (sprite/MCSceneLights.h).
        MCSetting{.Key = "HDLighting",
                  .Value = GHdLighting,
                  .Most = HdLightingNight,
                  .Boolean = false,
                  .Personal = HdLightingOn},
        // HDSunShadows draws objects' shadows darkening the ground instead of solid black (sprite/MCSceneLights.h).
        MCSetting{.Key = "HDSunShadows", .Value = GHdSunShadows},
        // HDClouds lets clouds' shadows drift over the world (sprite/MCSceneLights.h).
        MCSetting{.Key = "HDClouds", .Value = GHdClouds},
        // HDSway lets a forest's canopy sway before the wind (sprite/MCSceneLights.h).
        MCSetting{.Key = "HDSway", .Value = GHdSway},
        // HDRelief lets the sun show the world's relief, the HD ground's from the pack's relief maps
        // (sprite/MCSceneLights.h).
        MCSetting{.Key = "HDRelief", .Value = GHdRelief},
        // HDParticles draws flecks, debris, smoke, embers, splashes and wakes, its flecks flying as HDFlecks says;
        // HDShake lets large artillery strikes and buildings' ends shake the picture (sprite/MCParticles.h).
        MCSetting{.Key = "HDParticles", .Value = GHdParticles},
        MCSetting{.Key = "HDFlecks",
                  .Value = GHdFlecks,
                  .Least = static_cast<int32_t>(MCFleckStyle::Edge),
                  .Most = static_cast<int32_t>(MCFleckStyle::Falling),
                  .Boolean = false,
                  .Original = static_cast<int32_t>(MCFleckStyle::Edge),
                  .Personal = static_cast<int32_t>(MCFleckStyle::Edge)},
        MCSetting{.Key = "HDShake", .Value = GHdShake},
        // HDWeather shows the missions in their own weather, or every one in rain, a downpour, light snow, snow or a
        // blizzard (sprite/MCWeather.h).
        MCSetting{.Key = "HDWeather",
                  .Value = GHdWeather,
                  .Most = HdWeatherBlizzard,
                  .Boolean = false,
                  .Personal = HdWeatherOn},
        // HDFootprints keeps three times as many footprints and craters on the ground (engine/MCCraterManager.h).
        MCSetting{.Key = "HDFootprints", .Value = GHdFootprints},
        // HDTurns eases a mech's turns as drawn and draws its legs at their nearest facing or between two
        // (sprite/MCMechActor.h).
        MCSetting{.Key = "HDTurns", .Value = GHdTurns},
        // HDStops has a mech stopped mid-stride with its move held up hold its stride (sprite/MCMechActor.h).
        MCSetting{.Key = "HDStops", .Value = GHdStops},
        // HDSmoothMotion has walking mechs and the view glide between the original's pixels (camera/MCCamera.h).
        MCSetting{.Key = "HDSmoothMotion", .Value = GHdSmoothMotion},
        // MechBraking (gameplay) has mechs brake to a halt through their stopping art (sprite/MCMechStops.h), never in a
        // match. Off by default (7 Dec: it slowed captures and held up falls), for players who had it on too.
        MCSetting{.Key = "MechBraking",
                  .Value = GMechBraking,
                  .Personal = 0,
                  .Gameplay = true,
                  .DefaultBelow = PrefsBrakingOff},
        // BetterPathfinding (gameplay) has the player's running units find their way as a group: the shortest walk, round
        // slower ones, each to a spot of its own (object/MCGroupMoves.h). A match plays its host's.
        MCSetting{.Key = "BetterPathfinding", .Value = GBetterPathfinding, .Gameplay = true},
        // MoreUnits (gameplay) lets the player own 100 mechs and vehicles outside a match, not 50
        // (logistics/MCUnitLimits.h).
        MCSetting{.Key = "MoreUnits", .Value = GMoreUnits, .Gameplay = true},
        // FastestRoute plays a match joined from MechCommander Online's launcher over our links (linkup/MCSessionManager.h).
        MCSetting{.Key = "FastestRoute", .Value = GFastestRoute, .NeedsNoHd = true},
        // CampaignAllTech (gameplay) starts a new campaign with its tech base ALL: the side it doesn't sell joins its shop
        // (main/MCLogistics.h). Off by default in every build (you, 13 Dec).
        MCSetting{.Key = "CampaignAllTech", .Value = GCampaignAllTech, .Personal = 0, .Gameplay = true},
        // RepairWalkOut (gameplay) has a mech repaired at a repair bay walk out of it by itself (ai/MCRefit.h).
        MCSetting{.Key = "RepairWalkOut", .Value = GRepairWalkOut, .Gameplay = true},
        // RangeRings lets RANGE RINGS show the selected units' weapons' ranges on the ground, held or pressed
        // (iface/MCRangeRings.h); it needs none of the pack, so it's on (held) in a copy without HD too.
        MCSetting{.Key = "RangeRings",
                  .Value = GRangeRings,
                  .Most = RangeRingsToggle,
                  .Personal = RangeRingsHold,
                  .NeedsNoHd = true},
        // JumpRing shows the ground the selected units can all jump to while a jump is aimed (iface/MCJumpRing.h); as
        // RangeRings, on in a copy without HD too.
        MCSetting{.Key = "JumpRing", .Value = GJumpRing, .NeedsNoHd = true},
        // MenusStyle picks CLASSIC's menus (0.7.3's) or MODERN's for the room, briefing, PURCHASING and MECH BAY
        // (ui/MCMenusStyle.h): F7 there switches it, no row does.
        MCSetting{.Key = "MenusStyle",
                  .Value = GMenusStyle,
                  .Most = std::to_underlying(MCInterfaceStyle::Modern),
                  .Boolean = false,
                  .Original = std::to_underlying(MCInterfaceStyle::Classic),
                  .Personal = std::to_underlying(MCInterfaceStyle::Classic)},
        // InterfaceStyle picks 1998's interface (CLASSIC) or the remade one (MODERN) for the battle
        // (iface/MCInterfaceTypes.h). CLASSIC alone is offered while MODERN is rethought: no row sets it,
        // and a PREFS MODERN reads as CLASSIC; the tests and the recorder set GInterfaceStyle themselves.
        MCSetting{.Key = "InterfaceStyle",
                  .Value = GInterfaceStyle,
                  .Most = std::to_underlying(MCInterfaceStyle::Classic),
                  .Boolean = false,
                  .Original = std::to_underlying(MCInterfaceStyle::Classic),
                  .Personal = std::to_underlying(MCInterfaceStyle::Classic)},
        // Reports sends reports of the computer, how the game runs, its settings and its crashes, under a random ID, once
        // the player has seen what they hold (main/MCTelemetry.h): off until then, whatever the build.
        MCSetting{.Key = "Reports", .Value = GReports, .Personal = 0, .Player = true},
    };

    /// <summary>The defaults are the personal build's (<see cref="UseHdByDefault"/>).</summary>
    bool PersonalDefaults = false;
    /// <summary>The gameplay settings' defaults are the personal build's (<see cref="UsePersonalGameplay"/>).</summary>
    bool PersonalGameplay = false;

    /// <summary>A look DEFAULTS and ORIGINAL set (not the player's own answer, as REPORTS is).</summary>
    bool IsLook(const MCSetting& setting)
    {
        return !setting.Player;
    }
}

void UseHdByDefault()
{
    PersonalDefaults = true;
}

void UsePersonalGameplay()
{
    PersonalGameplay = true;
}

auto MCHdSettings::All() -> std::span<const MCSetting>
{
    return Settings;
}

auto MCHdSettings::Find(std::string_view key) -> const MCSetting&
{
    const auto found = std::ranges::find(Settings, key, &MCSetting::Key);

    if (found == Settings.end())
    {
        FatalMsg(std::format("MCHdSettings::Find: no HD setting {}", key));
    }

    return *found;
}

auto MCHdSettings::Default(const MCSetting& setting) -> int32_t
{
    const bool needsNoHd = setting.Gameplay || setting.NeedsNoHd;
    return PersonalDefaults || (needsNoHd && PersonalGameplay) ? setting.Personal : setting.Original;
}

auto MCHdSettings::Read(MCFitIniFile& file) -> void
{
    // Missing: a file from before PrefsVersion (main/MCSystemConfig.h).
    const int32_t format = file.Read<int32_t>("PrefsVersion").value_or(0);

    for (const MCSetting& setting : Settings)
    {
        if (format < setting.DefaultBelow)
        {
            setting.Value.get() = Default(setting);
        }
        else if (setting.Boolean)
        {
            int value = 0;
            const bool kept = file.ReadIdBoolean(setting.Key, value) == 0;
            setting.Value.get() = std::clamp(kept ? value : Default(setting), setting.Least, setting.Most);
        }
        else
        {
            setting.Value.get() =
                std::clamp(file.Read<int32_t>(setting.Key).value_or(Default(setting)), setting.Least, setting.Most);
        }
    }
}

auto MCHdSettings::Write(MCFitIniFile& file) -> void
{
    for (const MCSetting& setting : Settings)
    {
        // A setting at its default isn't written, so it follows the build; the player's own answers always are.
        if (!setting.Player && setting.Value.get() == Default(setting))
        {
            continue;
        }

        if (setting.Boolean && setting.Most > 1)
        {
            file.WriteIdNumberedBoolean(setting.Key, setting.Value.get());
        }
        else if (setting.Boolean)
        {
            file.WriteIdBoolean(setting.Key, setting.Value.get() != 0);
        }
        else
        {
            file.WriteIdLong(setting.Key, setting.Value.get());
        }
    }
}

auto MCHdSettings::Now() -> std::vector<int32_t>
{
    std::vector<int32_t> values;
    values.reserve(Settings.size());

    for (const MCSetting& setting : Settings)
    {
        values.push_back(setting.Value.get());
    }

    return values;
}

auto MCHdSettings::Restore(std::span<const int32_t> values) -> void
{
    if (values.size() != Settings.size())
    {
        FatalMsg(std::format("MCHdSettings::Restore: {} values for {} settings", values.size(), Settings.size()));
    }

    for (size_t i = 0; i < Settings.size(); i++)
    {
        Settings[i].Value.get() = values[i];
    }
}

auto MCHdSettings::UseDefaults() -> void
{
    for (const MCSetting& setting : Settings | std::views::filter(IsLook))
    {
        setting.Value.get() = Default(setting);
    }
}

auto MCHdSettings::UseOriginal() -> void
{
    for (const MCSetting& setting : Settings | std::views::filter(IsLook))
    {
        setting.Value.get() = setting.Original;
    }
}
