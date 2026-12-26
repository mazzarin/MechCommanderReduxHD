#include "stdafx.h"
#include "main/MCPrefs.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCKeyBindings.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCNewestJob.h"
#include "main/MCArtModes.h"
#include "main/MCBenchmark.h"
#include "main/MCPreviewMap.h"
#include "main/MCHdSettings.h"
#include "main/MCSystemConfig.h"
#include "platform/MCFileSystem.h"
#include "platform/MCPresenter.h"
#include "platform/MCRenderer.h"
#include "sound/MCSoundSystem.h"
#include "update/MCUpdateDisk.h"

#include <set>

int32_t GameDifficulty = 1;
bool Only45Pixel = false;
bool Force32MB = false;
bool Force16MB = false;
bool TouchpadNoticeSeen = MCPrefsDefaults::TouchpadNoticeSeen;
bool GraphicsDriverNoticeSeen = MCPrefsDefaults::GraphicsDriverNoticeSeen;
bool Direct3D9VSyncOff = MCPrefsDefaults::Direct3D9VSyncOff;

namespace
{
    /// <summary>Writes <paramref name="key"/> only when <paramref name="value"/> isn't its default.</summary>
    void WriteChanged(MCFitIniFile& prefs, std::string_view key, bool value, bool byDefault)
    {
        if (value != byDefault)
        {
            prefs.WriteIdBoolean(key, value);
        }
    }

    /// <summary>Writes <paramref name="key"/> only when <paramref name="value"/> isn't its default.</summary>
    void WriteChanged(MCFitIniFile& prefs, std::string_view key, int32_t value, int32_t byDefault)
    {
        if (value != byDefault)
        {
            prefs.WriteIdLong(key, value);
        }
    }

    /// <summary>Every setting at its default, as SavePrefs writes them: the format alone.</summary>
    void WriteDefaults(MCFitIniFile& prefs)
    {
        prefs.WriteBlock(PrefsBlock);
        prefs.WriteIdLong("PrefsVersion", PrefsVersion);
    }

    /// <summary>The settings as they are now (SavePrefs).</summary>
    void WriteSettings(MCFitIniFile& prefs)
    {
        // Port: the format, then only the settings that differ from their defaults (MCPrefsDefaults), so a missing key
        // follows the build and a release that changes a default reaches every player who never picked otherwise. The
        // original wrote them all, Use90Pixel and Force45Pixel too, which the port doesn't read.
        prefs.WriteBlock(PrefsBlock);
        prefs.WriteIdLong("PrefsVersion", PrefsVersion);
        WriteChanged(prefs, "PaletteCycle", GuiSystem().PaletteCycle != 0, MCPrefsDefaults::PaletteCycle);
        WriteChanged(prefs, "DirectDraw", GFullScreen != 0, MCPrefsDefaults::FullScreen);
        WriteChanged(prefs, "Force16Mb", Force16MB, MCPrefsDefaults::Force16Mb);
        WriteChanged(prefs, "Force32Mb", Force32MB, MCPrefsDefaults::Force32Mb);
        WriteChanged(prefs, "Difficulty", GameDifficulty, MCPrefsDefaults::Difficulty);
        WriteChanged(prefs, "Brightness", GuiSystem().GammaLevel, MCPrefsDefaults::Gamma);
        WriteChanged(prefs, "MusicVolume", int32_t{SoundSystem()->MusicLevel}, MCPrefsDefaults::MusicVolume);
        WriteChanged(prefs, "RadioVolume", int32_t{SoundSystem()->RadioLevel}, MCPrefsDefaults::RadioVolume);
        const int32_t effectsVolume = SoundSystem()->DigitalMasterVolume;
        WriteChanged(prefs, "SFXVolume", effectsVolume, MCPrefsDefaults::SfxVolume);
        // Port: the port-only keys. Original behaviour (OB-101): the hidden "Resolution" key is not written back.
        // The interface sounds play at the effects' volume when PREFS lacks theirs.
        WriteChanged(prefs, "InterfaceVolume", int32_t{SoundSystem()->InterfaceLevel}, effectsVolume);
        WriteChanged(prefs, "StretchToFit", GStretchToFit != 0, MCPrefsDefaults::StretchToFit);
        WriteChanged(prefs, "SoftwareCursor", GSoftwareCursor != 0, MCPrefsDefaults::SoftwareCursor);

        // VULKAN, the default, is where GRenderer starts.
        if (GRendererPreference != static_cast<int>(MCRendererKind::Vulkan))
        {
            prefs.WriteIdString("Renderer", MCRendererKindName(static_cast<MCRendererKind>(GRendererPreference)));
        }

        WriteChanged(prefs, "BattleResolution", GBattleResolution, MCPrefsDefaults::BattleResolution);
        WriteChanged(prefs, "ScrollSpeed", GScrollSpeed, AutoScrollSpeed);
        WriteChanged(prefs, "InterfaceSize", GInterfaceSize, AutoInterfaceSize);
        WriteChanged(prefs, "VSync", GVSyncPreference, MCPrefsDefaults::VSync);
        WriteChanged(prefs, "ShowFps", GShowFpsPreference != 0, MCPrefsDefaults::ShowFps);
        WriteChanged(prefs, "TouchpadNoticeSeen", TouchpadNoticeSeen, MCPrefsDefaults::TouchpadNoticeSeen);
        WriteChanged(prefs, "GraphicsDriverNoticeSeen", GraphicsDriverNoticeSeen,
                     MCPrefsDefaults::GraphicsDriverNoticeSeen);
        WriteChanged(prefs, "Direct3D9VSyncOff", Direct3D9VSyncOff, MCPrefsDefaults::Direct3D9VSyncOff);
        // Port: never a debug console's art mode (MCArtModes.h), but the player's own.
        {
            const MCPlayersArtScope playersArt;
            MCHdSettings::Write(prefs);
        }

        MCKeyBindings::WritePrefs(prefs);
    }

    /// <summary>For the tests: the disk the settings are written to (MakeDisk's without one; SetPrefsDisk).</summary>
    std::function<std::unique_ptr<MCUpdateDisk>()>& PrefsDisk()
    {
        static std::function<std::unique_ptr<MCUpdateDisk>()> make;
        return make;
    }

    /// <summary>The disk the settings are written to: the tests' (SetPrefsDisk), else the game's.</summary>
    std::unique_ptr<MCUpdateDisk> MakePrefsDisk()
    {
        const std::function<std::unique_ptr<MCUpdateDisk>()>& make = PrefsDisk();
        return make ? make() : MakeDisk();
    }

    /// <summary>
    /// What <paramref name="fill"/> writes, as the settings file <paramref name="target"/> holds it, made in memory (the
    /// game's thread's only part of a save of the settings).
    /// </summary>
    std::string SettingsBytes(std::string_view target, const std::function<void(MCFitIniFile&)>& fill)
    {
        MCFitIniFile prefs;

        if (const int32_t result = prefs.Open(target, MCFileMode::CreateInMemory); result != 0)
        {
            SDL_Log("Settings: %.*s can't be made in memory (%#x)", static_cast<int>(target.size()), target.data(),
                    static_cast<uint32_t>(result));
            return {};
        }

        fill(prefs);
        const std::vector<uint8_t> image = prefs.CloseToImage();
        return {image.begin(), image.end()};
    }

    /// <summary>
    /// Port-only (Redux HD, the WIP 15 review's #6): the settings' saves (SavePrefs), written to the disk on a thread of
    /// its own, so the frame never waits on the disk: the latest snapshot asked for, one still waiting replaced by a
    /// newer one (which holds every setting). The game's quit, and a read of prefs.cfg, wait for the last (Finish).
    /// </summary>
    MCNewestJob<bool>& PrefsWrites()
    {
        static MCNewestJob<bool> writes;
        return writes;
    }

    /// <summary>Settings snapshot <paramref name="bytes"/> written to <paramref name="path"/> (PrefsWrites' thread).</summary>
    bool WriteSnapshot(const std::filesystem::path& path, const std::string& bytes)
    {
        // Port-only (the WIP 16 review): what a crash mid-save left beside the file taken away, once a run.
        static std::set<std::filesystem::path> swept;

        if (swept.insert(path).second)
        {
            SweepBeside(path);
        }

        // None made in memory (SettingsBytes logged why): the file is left as it was, never emptied.
        if (!bytes.empty() && PutBytesDurably(*MakePrefsDisk(), path, bytes))
        {
            return true;
        }

        SDL_Log("Settings: %s isn't saved; the file is as it was", MCFileSystem::ToUtf8(path).c_str());
        return false;
    }
}

bool WritePrefsDurably(std::string_view target, const std::function<void(MCFitIniFile&)>& fill)
{
    // OB-245 (fixed): written beside it, then put in its place on the disk, so a write cut short (a power cut, a full
    // disk) leaves the old settings whole. The original emptied prefs.cfg first and checked no write: one cut short
    // lost the settings, and the game then refused to start until the file was deleted. Port-only (Redux HD): beside
    // it under a name of its own (BesideName), so two copies of the game never write into each other's; after the
    // saves asked before (SavePrefs), so they land in order.
    FinishPrefsWrites();
    const std::string bytes = SettingsBytes(target, fill);

    if (!bytes.empty() && PutBytesDurably(*MakePrefsDisk(), MCFileSystem::ResolveWrite(target), bytes))
    {
        return true;
    }

    SDL_Log("Settings: %.*s can't be written; it's kept as it was", static_cast<int>(target.size()), target.data());
    return false;
}

std::vector<uint8_t> DefaultPrefsImage()
{
    const std::string bytes = SettingsBytes(PrefsFile, WriteDefaults);
    return {bytes.begin(), bytes.end()};
}

bool WriteDefaultPrefs(std::string_view target)
{
    return WritePrefsDurably(target, WriteDefaults);
}

uint64_t SavePrefs()
{
    // Port-only (Redux HD): a benchmark's looks are its own, never the player's (main/MCBenchmark.h).
    if (MCBenchmark::Running())
    {
        SDL_Log("SavePrefs: a benchmark is running; the settings aren't saved");
        return 0;
    }

    // Port-only (Redux HD): nor is a map's preview's anything to keep (main/MCPreviewMap.h).
    if (MCPreviewMap::Running())
    {
        SDL_Log("SavePrefs: a map's preview is running; the settings aren't saved");
        return 0;
    }

    // Port-only (Redux HD, the WIP 15 review's #6): the settings as they are now made here, in memory; the disk's work
    // (the write, its flushes, the rename) on the writer's thread.
    const std::string target = MCFileSystem::SettingsToWrite(PrefsFile);
    return PrefsWrites().Ask([path = MCFileSystem::ResolveWrite(target), bytes = SettingsBytes(target, WriteSettings)]
                             { return WriteSnapshot(path, bytes); });
}

std::optional<bool> PrefsWritten(uint64_t write)
{
    return write == 0 ? std::optional<bool>(true) : PrefsWrites().Ended(write);
}

void FinishPrefsWrites()
{
    PrefsWrites().Finish();
}

void SetPrefsDisk(std::function<std::unique_ptr<MCUpdateDisk>()> make)
{
    FinishPrefsWrites();
    PrefsDisk() = std::move(make);
}

namespace
{
    /// <summary>
    /// Port-only: the size <paramref name="steps"/> of <paramref name="stops"/> (smallest first) on from
    /// <paramref name="size"/>, within them; a size not among them counts as the first.
    /// </summary>
    int SteppedAmong(std::span<const int> stops, int size, int steps)
    {
        const auto found = std::ranges::find(stops, size);
        const ptrdiff_t index = found != stops.end() ? std::distance(stops.begin(), found) : 0;
        const ptrdiff_t last = std::ssize(stops) - 1;
        return stops[static_cast<size_t>(std::clamp<ptrdiff_t>(index + steps, 0, last))];
    }
}

int InterfaceSizeOfUiLines(int size, int lines)
{
    if (size == AutoInterfaceSize || !std::ranges::contains(UiResolutions, lines))
    {
        return size;
    }

    const int same = size * MaxUiResolution / lines;
    return *std::ranges::min_element(InterfaceSizes, {}, [same](int each) { return std::abs(each - same); });
}

int SteppedInterfaceSize(int size, int steps)
{
    return SteppedAmong(InterfaceSizes, size, steps);
}

bool StepInterfaceSize(int steps)
{
    // AUTO steps on from the size it picks for the display, and a step back onto that size is AUTO again. Port fix:
    // AUTO can take a whole number of window lines a line (MCDisplay::FollowingScreenSize), which can put its size
    // between the choices (180% in a 1200-line window) or past them (225% at 1440 lines): a stop of its own among them,
    // where the keys had stepped from it as from the original's.
    const int autoSize = GuiSystem().AutoInterfaceSizeNow();
    std::vector<int> stops(InterfaceSizes.begin(), InterfaceSizes.end());

    if (!std::ranges::binary_search(stops, autoSize))
    {
        stops.insert(std::ranges::upper_bound(stops, autoSize), autoSize);
    }

    const int size = GInterfaceSize == AutoInterfaceSize ? autoSize : GInterfaceSize;
    const int stepped = SteppedAmong(stops, size, steps);

    if (stepped == size)
    {
        return false;
    }

    GInterfaceSize = stepped == autoSize ? AutoInterfaceSize : stepped;
    SavePrefs();
    return true;
}
