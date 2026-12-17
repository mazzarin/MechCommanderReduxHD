#pragma once

// Port-only (the workspace's SPEC-mission-save.md, "Tests"): what the tests of saving in a mission share: the clock kept
// in step, the campaign as text, a save loaded as a player loads it, and a mission played with saves taken on the way,
// each then loaded and played again.

#include "BattleState.h"
#include "save/MCBattleSave.h"

#include <SDL3/SDL_scancode.h>
#include <filesystem>
#include <functional>

namespace MCSavedPlay
{
    /// <summary>
    /// How far into its millisecond the clock is. The script timers count whole ones, so two runs whose frames fall
    /// differently within them part by one.
    /// </summary>
    uint64_t ClockPhase();
    /// <summary>The clock moved within its millisecond, to <paramref name="phase"/>.</summary>
    void MoveClockTo(uint64_t phase);

    /// <summary>The live battle as text, a part of its state each (MCTestGame::PartListing).</summary>
    using MCListings = std::array<std::string, MCTestGame::StatePartCount>;
    MCListings Listings();

    /// <summary>The lines two texts differ in, a few of them, each with the section it is in.</summary>
    void ShowDifferences(std::string_view name, const std::string& before, const std::string& after);
    void ShowDifferences(const MCListings& before, const MCListings& after);

    /// <summary>
    /// Whether a battle as written would load: each limit a load holds its values to held the live battle too. Says
    /// which didn't, and <paramref name="when"/>.
    /// </summary>
    bool Fits(const MCBattleSave::MCWritten& written, std::string_view when);

    /// <summary>The campaign as a save made now holds it, but the clocks of the time the player took.</summary>
    std::string CampaignText();

    /// <summary>Frames until <paramref name="done"/>; whether it came.</summary>
    bool WaitFor(const std::function<bool()>& done);

    /// <summary>A key pressed and let go as a player does, between two frames.</summary>
    void Press(SDL_Scancode key);

    /// <summary>The real path of the save <paramref name="name"/> of the campaign being played.</summary>
    std::filesystem::path PathOf(std::string_view name);

    /// <summary>The save <paramref name="name"/> of the campaign being played loaded as LOAD GAME loads it, its battle in and paused.</summary>
    void LoadAsAPlayer(const std::string& name);

    /// <summary>The pause menu's RESUME, from the keys.</summary>
    void Resume();

    /// <summary>
    /// What is kept beside a save for another machine or a later build to load it by (<c>&lt;name&gt;.txt</c>): how it was
    /// played, and the battle's state at the save and after each frame that followed.
    /// </summary>
    struct MCKept
    {
        /// <summary>The frames a second it was played at, and the frame it was saved after.</summary>
        int32_t Rate = 0;
        int32_t Frame = 0;
        uint64_t ClockPhase = 0;
        std::string Cause;
        std::vector<MCTestGame::MCPartHashes> States;
    };

    void WriteKept(const std::filesystem::path& path, const MCKept& kept);
    std::optional<MCKept> ReadKept(const std::filesystem::path& path);

    /// <summary>
    /// The kept save at <paramref name="path"/> loaded in this game: whether each value read back from the battle is the
    /// file's, and whether the battle goes on as it did, <paramref name="frame"/> giving a frame's orders by its rate and
    /// number and running it. Says what it found, a line; and which of the two failed.
    /// </summary>
    struct MCKeptLoad
    {
        bool Loaded = false;
        bool ValuesSame = false;
        bool PlayedSame = false;
    };

    MCKeptLoad LoadKept(const std::filesystem::path& path, const std::function<void(int32_t, int32_t)>& frame);

    /// <summary>
    /// One play of a mission with saves taken as it goes: at its start, at the first contact, as each objective changes
    /// and halfway. Each is then loaded as a player loads it and the same frames played again: each frame's state is the
    /// one it had the first time.
    /// </summary>
    class MCMoments
    {
    public:
        /// <summary>
        /// <paramref name="frame"/> gives a frame's orders, by its number and the battle alone, and runs it; each save is
        /// played <paramref name="after"/> frames on, the last to the end of the play; <paramref name="frames"/> is the
        /// play's length.
        /// </summary>
        MCMoments(std::function<void(int32_t)> frame, int32_t frames, int32_t after);

        /// <summary>
        /// Every frame's state kept as text too (a megabyte or more each), so a save that parts names the lines that do.
        /// </summary>
        void KeepListings() { _KeepsListings = true; }

        /// <summary>
        /// Each save and its <see cref="MCKept"/> copied to <paramref name="folder"/>, as "<paramref name="name"/> 0" and
        /// on; the play's rate <paramref name="rate"/>.
        /// </summary>
        void KeepIn(std::filesystem::path folder, std::string name, int32_t rate);

        /// <summary>Frame <paramref name="frame"/> has run: its state kept, and a save taken where there's cause.</summary>
        void Played(int32_t frame);

        /// <summary>Every save loaded and played on, a line each; the battle left at the end of the play. Whether all went the same.</summary>
        bool Replay(std::string_view label);

    private:
        struct MCMoment
        {
            int32_t Frame = 0;
            std::string Cause;
            std::string Name;
            uint64_t ClockPhase = 0;
            MCListings Listed;
        };

        void Save(int32_t frame, std::string cause);
        void Keep(const MCMoment& moment, size_t at) const;
        /// <summary>Why the battle is saved now; empty for no cause.</summary>
        std::string CauseNow(int32_t frame);

        std::function<void(int32_t)> _Frame;
        int32_t _Frames = 0;
        int32_t _After = 0;
        bool _Met = false;
        std::vector<int32_t> _Objectives;
        std::vector<MCTestGame::MCPartHashes> _States;
        bool _KeepsListings = false;
        std::filesystem::path _KeepFolder;
        std::string _KeepName;
        int32_t _Rate = 0;
        std::vector<MCListings> _Listings;
        std::vector<MCMoment> _Moments;
    };
}
