#pragma once

// Port-only (Redux HD): the one order every mission ends in, its steps each run once (MCMission::EndBattle,
// MCMission::GoOn): the result settled, what it gives gathered, the save made, the other players told, the results
// shown, the one way on taken, the mission unloaded. A step another caller asks for again does nothing, and a way on
// asked for after the first is passed over, so nothing is paid, saved or told twice, whoever asks: the player's
// buttons, the room (network/MCRoomEnd), a session lost, the game stopping.

/// <summary>A mission's end's steps, in their order.</summary>
enum class MCEndStep : uint8_t
{
    /// <summary>The battle over, its result final: its callbacks stopped, the tonnage bonus counted.</summary>
    Settle,
    /// <summary>What the results show and what the mission gives (a campaign's results file, co-op's of every seat).</summary>
    Gather,
    /// <summary>A win kept: the campaign at its next mission, co-op's host's, a guest's copy of it, a solo mission's mark.</summary>
    Save,
    /// <summary>The other players told: co-op's save sent; a player who quit the battle leaves the session.</summary>
    Tell,
    /// <summary>The results on the screen.</summary>
    Show,
    /// <summary>The one way on (<see cref="MCWayOn"/>).</summary>
    Go,
    /// <summary>The mission's world taken down.</summary>
    Unload
};

/// <summary>Where a mission's end goes: one place, the first asked for.</summary>
enum class MCWayOn : uint8_t
{
    /// <summary>The campaign's next briefing (a win's NEXT MISSION).</summary>
    NextMission,
    /// <summary>The same mission's briefing (a loss's REPLAY MISSION, an ABORT's).</summary>
    SameMission,
    /// <summary>The same mission at once, with the same force (RETRY).</summary>
    Retry,
    /// <summary>SOLO MISSIONS (a single mission won).</summary>
    SoloMissions,
    /// <summary>The single mission's briefing again (lost).</summary>
    SoloAgain,
    /// <summary>The campaign's end: its movies, then the main menu.</summary>
    CampaignEnd,
    /// <summary>A match's or a co-op mission's: where its room goes on (MCRoomEnd::AfterMatch).</summary>
    Room,
    /// <summary>Nowhere: the game stops, or another mission is being read in this one's place.</summary>
    Nowhere
};

/// <summary>Which steps of the mission's end have run, and its way on.</summary>
class MCMissionEnding
{
public:
    static constexpr size_t Steps = static_cast<size_t>(MCEndStep::Unload) + 1;

    /// <summary>A mission starts: no step of its end has run.</summary>
    void Start();

    /// <summary>
    /// Step <paramref name="step"/> starts, the log saying what it <paramref name="does"/>: false, and it mustn't run, when
    /// it ran already. One before it that hasn't run never will (a session lost in battle has no results to show): said
    /// in the log, and counted as run.
    /// </summary>
    [[nodiscard]] bool Take(MCEndStep step, std::string_view does);

    /// <summary>Whether <paramref name="step"/> has run.</summary>
    bool Took(MCEndStep step) const { return static_cast<size_t>(step) < _Next; }

    /// <summary>
    /// The result settled goes <paramref name="way"/>, unless another is asked for (RETRY, the game stopped): what comes
    /// after, as another game's late word, changes neither what the mission gave nor where it goes.
    /// </summary>
    void SettleOn(MCWayOn way) { _Way = way; }

    /// <summary>The way on: the one taken (<see cref="GoTo"/>), else the result's, none till it's settled.</summary>
    std::optional<MCWayOn> Way() const { return _Way; }

    /// <summary>The way on taken, the first asked for: false for one after it, said in the log.</summary>
    [[nodiscard]] bool GoTo(MCWayOn way);

    /// <summary>The tests': called as each step starts, and after the last (a game stopped dead there).</summary>
    static void SetWatch(std::function<void(MCEndStep step)> watch);

    /// <summary>A step's and a way's names, as the log has them.</summary>
    static std::string_view NameOf(MCEndStep step);
    static std::string_view NameOf(MCWayOn way);

private:
    /// <summary>The first step that hasn't run.</summary>
    size_t _Next = 0;
    std::optional<MCWayOn> _Way;
};
