#pragma once

class MCMechWarrior;
class MCMover;
class MCScenario;

/// <summary>The skills a results line shows, in its order (gunnery, piloting, jumping, sensors).</summary>
extern const std::array<int32_t, 4> ResultsSkillOrder;

/// <summary>One pilot's line on the results screen.</summary>
/// <remarks>
/// Single player fills it as below. Multiplayer leaves <see cref="Skills"/> at 0, keeps the pilot's kills in
/// <see cref="OldRank"/>, and sorts on kills * -10000 plus the armor and (twice) the internal structure the pilot's
/// 'Mech lost.
/// </remarks>
struct MCMissionPilotResult
{
    /// <summary>The pilot (the scenario's, which outlives the results screen).</summary>
    std::weak_ptr<MCMechWarrior> Warrior;
    /// <summary>The pilot's four skills at the end of the scenario (truncated), before any skill-ups are applied.</summary>
    std::array<int32_t, 4> Skills{};
    /// <summary>The pilot's rank before this scenario (multiplayer: the pilot's kills).</summary>
    int32_t OldRank = 0;
    /// <summary>Sort key, ascending (see <see cref="PilotSortKey"/>).</summary>
    int32_t SortKey = 0;
};

/// <summary>
/// Port-only (the 0.8.6 trial's playtest): a co-op player's MechWarriors on every player's results, under the player's
/// name (their seat's).
/// </summary>
struct MCMissionPilotGroup
{
    std::string Name;
    /// <summary>Their lines, sorted as a mission's own.</summary>
    std::vector<MCMissionPilotResult> Pilots;
    /// <summary>Whether they are this game's own seat's (its results' <see cref="MCMissionResults::Pilots"/>).</summary>
    bool Own = false;
};

/// <summary>A commander's kill total on the multiplayer results screen.</summary>
struct MCMissionCommanderScore
{
    /// <summary>The commander (the session's player number).</summary>
    int32_t CommanderId = 0;
    /// <summary>The kills of the commander's pilots; -1 when the commander has no pilots.</summary>
    int32_t Score = -1;
    /// <summary>Port-only (Redux HD): the map's third side's units lost (its line's); 0 for a player's.</summary>
    int32_t Losses = 0;
};

/// <summary>The kill and loss statistics of the results screen, in the order it lists them.</summary>
struct MCMissionStatistics
{
    /// <summary>
    /// Enemy units destroyed or disabled (single player: the clan list, marines left out; multiplayer: the disabled
    /// units of the other teams' pilots).
    /// </summary>
    int32_t EnemyUnitsHit = 0;
    /// <summary>Of those, the BattleMechs.</summary>
    int32_t EnemyMechsDestroyed = 0;
    /// <summary>Enemy pilots killed (warrior status 4).</summary>
    int32_t EnemyPilotsKilled = 0;
    /// <summary>Player units destroyed or disabled.</summary>
    int32_t PlayerUnitsHit = 0;
    /// <summary>Of those, the BattleMechs (single player: only ones with a network player id).</summary>
    int32_t PlayerMechsDestroyed = 0;

    /// <summary>The five values in the screen's order.</summary>
    std::array<int32_t, 5> Values() const
    {
        return {EnemyUnitsHit, EnemyMechsDestroyed, EnemyPilotsKilled, PlayerUnitsHit, PlayerMechsDestroyed};
    }
};

/// <summary>A commander's line on a match's results: its place by kills, the player's name, the kills.</summary>
struct MCCommanderLine
{
    /// <summary>The place (1-6) by kills, among the commanders listed.</summary>
    int32_t Place = 0;
    /// <summary>The player's name (kept: the session may be left before the results close).</summary>
    std::string Name;
    /// <summary>The session's player number (the player's colour).</summary>
    int32_t Number = -1;
    int32_t Score = 0;
    /// <summary>The room's team (1 or 2) the commander's pilots fought for; 0 when it can't be told.</summary>
    int32_t Team = 0;
    /// <summary>
    /// Port-only (Redux HD): the map's third side's line (MCMatchFeature::Renegades), under its name, with the
    /// units they lost; a player's line has none.
    /// </summary>
    std::optional<int32_t> Losses;
};

/// <summary>What the results screen shows: worked out once, when the scenario ends.</summary>
struct MCMissionResults
{
    /// <summary>The statistics.</summary>
    MCMissionStatistics Statistics;
    /// <summary>The pilot lines, sorted.</summary>
    std::vector<MCMissionPilotResult> Pilots;
    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest): a co-op mission's every player's MechWarriors, this game's own first (its
    /// <see cref="Pilots"/>), the others' in their seats' order; empty outside co-op.
    /// </summary>
    std::vector<MCMissionPilotGroup> PilotGroups;
    /// <summary>
    /// The commanders a match has: its players' and (Redux HD) its map's computer units' and the Renegades'
    /// (MCForces::MaxCommanders).
    /// </summary>
    static constexpr size_t MaxCommanders = 9;

    /// <summary>Multiplayer: every commander's score, best first.</summary>
    std::array<MCMissionCommanderScore, MaxCommanders> Commanders{};
    /// <summary>
    /// Port-only (Redux HD): a match's commanders by kills, named while its session was there
    /// (MCMissionEnd::CommanderLines); empty for a campaign's.
    /// </summary>
    std::vector<MCCommanderLine> CommanderLines;
    /// <summary>
    /// Port-only (Redux HD): the name of a match map's third side (MCThirdSide::Name), whose line is its commander's
    /// (MCForces::RenegadesCommander); empty in a match without one.
    /// </summary>
    std::string ThirdSideName;
    /// <summary>Single player: the points of the objectives that succeeded.</summary>
    int32_t ResourcePointsEarned = 0;
};

/// <summary>
/// The single-player sort key of a pilot of rank <paramref name="rank"/>: (3 - rank) * 10000, plus, for each of the
/// first three letters of <paramref name="callsign"/>, (letter * 10) XOR (2, 1, 0) (OB-058: meant as letter * 10^n).
/// </summary>
int32_t PilotSortKey(int32_t rank, std::string_view callsign);

/// <summary>
/// A won scenario's skill-up of one skill: each rank's worth of <paramref name="points"/> buys one rank, at most three
/// and not past <paramref name="maxSkill"/>; the points are spent even when no rank is left to buy.
/// </summary>
/// <returns>The ranks gained.</returns>
int32_t ApplySkillUps(float& rank, float& points, float maxSkill);

/// <summary>
/// The experience a scenario's end gives MechWarrior <paramref name="warrior"/> of 'Mech <paramref name="vehicle"/>, as
/// single player's results give its pilots: its sensors' skill points from its 'Mech's contacts, its piloting's rank
/// added to its piloting's points, and, when the scenario was won (<paramref name="scenarioResult"/> over 3), each
/// skill's skill-ups (<see cref="ApplySkillUps"/>); its rank worked out again.
/// </summary>
void ApplyMissionExperience(MCMechWarrior& warrior, const MCMover& vehicle, uint32_t scenarioResult);

/// <summary>
/// Single player's line of MechWarrior <paramref name="warrior"/> of 'Mech <paramref name="vehicle"/>: its rank and
/// skills as the scenario left them, then the experience its end gives it (<see cref="ApplyMissionExperience"/>), and its
/// sort key.
/// </summary>
MCMissionPilotResult PilotResult(const std::shared_ptr<MCMechWarrior>& warrior, const MCMover& vehicle,
                                 uint32_t scenarioResult);

/// <summary>Sorts pilot lines by their key, ascending, as MCX.EXE's qsort did (equal keys included).</summary>
void SortPilotResults(std::span<MCMissionPilotResult> pilots);

/// <summary>Sorts commander scores best first, as MCX.EXE's qsort did (equal scores included).</summary>
void SortCommanderScores(std::span<MCMissionCommanderScore> scores);

/// <summary>Whether the home side (alignment <paramref name="homeAlignment"/>) lost a multiplayer game.</summary>
bool HomeSideLost(uint32_t scenarioResult, int32_t homeAlignment);

/// <summary>
/// Single player: counts the kills and losses, builds the home side's pilot lines (applying the skill-ups of a won
/// scenario), sorts them and totals the objectives' points.
/// </summary>
MCMissionResults GatherSinglePlayerResults(const MCScenario& scenario, uint32_t scenarioResult);

/// <summary>Multiplayer: counts the kills and losses, every pilot's line and every commander's score.</summary>
MCMissionResults GatherMultiplayerResults(const MCScenario& scenario);
