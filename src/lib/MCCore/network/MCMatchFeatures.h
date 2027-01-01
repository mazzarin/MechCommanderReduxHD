#pragma once

// Port-only (Redux HD): what a match map can need of every game in its room beyond 1998's messages (its room packet's
// Needs), as the second rules word the games say they have: the gate that keeps a room on such a map to the builds
// that play it, while rooms on any other map mix builds as before (network/MCMultiPlayer.h's join card and rules
// messages carry the word).

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only (Redux HD): the second rules word, what a map can need of every game in its room (its room packet's
/// <c>Needs</c>, <see cref="MCMatchNeedsOf"/>), as bits. A player's build says the features it has after its first rules
/// word, in its join card and its rules message, which older builds read only as far as that first word; the host
/// says every player's after their first words too. A room whose map needs a feature lets in only games that have
/// it, and holds its start while anyone in it lacks one; any other map plays 1998's messages, so rooms on it mix
/// builds as before. Each feature is a bit of its own and a word in <see cref="MCMatchFeatureNames"/>: a build that
/// doesn't know a map's word can't play the map, and doesn't list it.
/// </summary>
namespace MCMatchFeature
{
    /// <summary>
    /// More turrets than 1998's turret messages number (MCMultiPlayer::MaxTurrets1998): the roster up to
    /// MCMultiPlayer::MaxWideTurrets, the turrets' targets and fire in the wide turret messages
    /// (network/MCWideTurretMessages.h).
    /// </summary>
    inline constexpr uint32_t ManyTurrets = 1;
    /// <summary>
    /// Turrets on the Renegades' side (MCRenegadesAlignment), everyone's enemy: they fire on both teams' units and both
    /// teams attack them, until a script changes their side (objectChangeSides).
    /// </summary>
    inline constexpr uint32_t RogueTurrets = 2;
    /// <summary>
    /// The map's own units, run by the computer (main/MCMatchComputerUnits.h): its mission's parts but the player's
    /// stand-ins, in every game's start file, each side's under its computer commander (MCForces::ComputerCommander),
    /// which no player orders; the server runs them by their brains, and the others see them by its updates.
    /// </summary>
    inline constexpr uint32_t ComputerUnits = 4;
    /// <summary>
    /// More units than 1998's messages number (MCMultiPlayer::MaxMovers1998): the roster up to MCMultiPlayer::MaxMovers,
    /// their updates in the wide mover update (network/MCWideMoverMessages.h), the start flags, fire and critical hits
    /// past 24 as 1998's messages go on to them, and the chunks' roster indexes in six bits.
    /// </summary>
    inline constexpr uint32_t ManyUnits = 8;
    /// <summary>
    /// The map's third side (MCThirdSide), named by its mission (Renegades unless it says otherwise): the enemy of both
    /// players' teams (MCRenegadesAlignment), as a team of its own (MCForces::RenegadesId) with its own eyes, sensors and
    /// contacts; or, with <see cref="AlliedSide"/>, alongside one. The map's computer units on it (a mission part's
    /// TeamId 3) go under its commander (MCForces::RenegadesCommander), whose line the results show; its turrets are
    /// those a script puts on side 3. The players' team rosters (a script's 500 and 501) leave it out.
    /// </summary>
    inline constexpr uint32_t Renegades = 16;
    /// <summary>
    /// More units than ManyUnits' messages number (MCMultiPlayer::MaxManyMovers): the roster up to MCMultiPlayer::MaxMovers,
    /// every unit named in 16 bits where a message or chunk names one (network/MCMoreUnitsMessages.h): the mover update,
    /// the weapon fire (its chunks a word and a half), the critical hits and the turrets' targets in messages of their
    /// own; the status, order and kill chunks read in 16 bits, a hit's in the ten its spare bits give.
    /// </summary>
    inline constexpr uint32_t MoreUnits = 32;
    /// <summary>
    /// The map's third side fights alongside a team (its mission's <c>ThirdSideAlly</c>, MCThirdSide::Ally): its units
    /// on that team, with its alignment, eyes and contacts, and its turrets and structures (a script's side 3) the
    /// team's. A game with <see cref="Renegades"/> alone would play the side as both teams' enemy.
    /// </summary>
    inline constexpr uint32_t AlliedSide = 64;
    /// <summary>
    /// The map's weather isn't clear (its mission's [Environment] Weather): every game plays the weather's play
    /// (mission/MCWeatherPlay.h, MCMatchRule::WeatherPlay), which a game has with that rule (an earlier Redux HD's too,
    /// whose join card says no such feature: MCFeaturesHad).
    /// </summary>
    inline constexpr uint32_t WeatherPlay = 128;
    /// <summary>
    /// The map is at night (its mission's [Environment] TimeOfDay; dusk's sight is in its own data, played by all):
    /// every game plays the night lights (mission/MCNightLights.h, MCMatchRule::NightLights), which a game has with that
    /// rule (MCFeaturesHad).
    /// </summary>
    inline constexpr uint32_t NightLights = 256;
    /// <summary>
    /// A co-op campaign's mission (the workspace's SPEC-coop.md): two or three players on one side against the
    /// mission's own forces, its script run by the host's game alone and its effects sent to every guest
    /// (abl/MCAblCoopLedger.h). A co-op room needs it of every game, with the features it relies on
    /// (<see cref="CoopRelies"/>): a game without it, MCX.EXE and older builds among them, is turned away at the door.
    /// </summary>
    inline constexpr uint32_t Coop = 512;
    /// <summary>
    /// What co-op relies on: the mission's units, as many as it has (MoreUnits), run by the host under the computer
    /// commanders (ComputerUnits), its allies alongside the players (AlliedSide), and its turrets, as many as it has
    /// (ManyTurrets: 5-7 and three of the expansion's missions have more than 1998's 64). A co-op room needs them with
    /// <see cref="Coop"/>, which names them all to a player (MCFeatureRows).
    /// </summary>
    inline constexpr uint32_t CoopRelies = MoreUnits | ComputerUnits | AlliedSide | ManyTurrets;
    /// <summary>
    /// No map's need: the build takes REMATCH for every player (SPEC-rematch.md; network/MCRematch.h): each player
    /// chooses REMATCH or DONE on their own results (MCMPMessageType::RematchChoice), and its game follows the room's
    /// next session under its results, hosted there by the room's host (network/MCRoomEnd.h). A host offers it only where
    /// its own build has it; a guest without it is pulled through its games list as before (MCMatchRule::Rematch). (512
    /// is co-op's.)
    /// </summary>
    inline constexpr uint32_t RematchAll = 1024;
    /// <summary>
    /// The map's computer units (<see cref="ComputerUnits"/>) play their orders: each pilot's section of its mission's
    /// brain parameter file, carried into the match's start file (main/MCMatchComputerUnits.h). A game without it starts
    /// them without orders, a different battle, so a map whose units have orders needs it (MCNeedsOf, from the mission
    /// itself), and a match without it in force plays them without (MCLogistics::PrepareMultiplayerScenario).
    /// </summary>
    inline constexpr uint32_t UnitOrders = 2048;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Planning orders"): a co-op campaign's orders, seat states and drops name
    /// each 'Mech, vehicle and MechWarrior by its number in its seat. A co-op room needs it with <see cref="Coop"/>: a
    /// game whose orders named them by their rows is turned away at the door, told it's for CO-OP.
    /// </summary>
    inline constexpr uint32_t CoopNumbers = 4096;
    /// <summary>
    /// No map's need: a team's tech base can be All (MCTechBase::All), whose shop sells both sides' 'Mechs and
    /// components. A room with a team on All needs it of every game (MCRoomModel::TechNeeds): an earlier one keeps the
    /// team's last tech base and would fill its shop with that side's alone.
    /// </summary>
    inline constexpr uint32_t AllTech = 8192;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Planning orders"): a co-op seat's state carries what its save leaves out
    /// (MCCoopUnsaved) before it. A co-op room needs it with <see cref="Coop"/>: a game without it would read no seat
    /// state, so it's turned away at the door, told it's for CO-OP.
    /// </summary>
    inline constexpr uint32_t CoopStates = 16384;
    /// <summary>
    /// No map's need (Port-only, Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): the build
    /// takes its host's hand-over of the room to an MCO player (network/MCRoomEnd.h's ToMco), its seat there kept. A host
    /// tells an earlier build its room closed.
    /// </summary>
    inline constexpr uint32_t McoHandOn = 32768;
    /// <summary>
    /// No map's need, nor a build's but a game's own: it was started from its menus, not by a launcher (-host, -join),
    /// whose game leaves it out (MCOwnFeatures). A launcher's game stays in a match's planning while a player of these
    /// does, one of its teams empty or not (MCMultiPlayer::MatchPlansOn). An earlier build never says it.
    /// </summary>
    inline constexpr uint32_t FromMenus = 65536;
    /// <summary>
    /// No map's need: the build takes a match's critical hits and ejections among its host's hits, where they fall, as a
    /// co-op mission's (MCMultiPlayer::HitsInOrder). In force in a match whose every game has it; with an earlier one
    /// there, the critical hits' own message and the mover update's flag tell of them, as in 1998. (131072 is the kept
    /// room's.)
    /// </summary>
    inline constexpr uint32_t HitsInOrder = 262144;
    /// <summary>
    /// No map's need, nor a co-op room's (Port-only; the workspace's SPEC-coop.md, "Planning orders"): the build takes a
    /// co-op seat's state as what changed in it (MCMPMessageType::CoopSeatChange). A host sends an earlier build each state
    /// whole.
    /// </summary>
    inline constexpr uint32_t CoopChanges = 524288;
    /// <summary>
    /// No map's need: the build counts a match's teams by their slots in its room (MCMultiPlayer::TeamOf). An earlier
    /// host counts by the session's groups, where a player can be on both teams, so its guests share out the points and
    /// the drop's weight as it does (MCMultiPlayer::TeamShares).
    /// </summary>
    inline constexpr uint32_t TeamsBySlots = 1048576;
    /// <summary>
    /// No map's need, nor a co-op room's (Port-only; the workspace's SPEC-coop.md, "The mission's start file"): the build
    /// groups a co-op player's units by their lances. In force in a co-op mission of two players whose games both have it:
    /// they share the mission's third lance (MCLogistics::ShareCoopThirdLance). An earlier build's start file would put a
    /// player's units there in the places of its own lance's.
    /// </summary>
    inline constexpr uint32_t CoopLances = 2097152;
    /// <summary>
    /// No map's need, nor a co-op room's (Port-only; the workspace's SPEC-coop.md, "The mission's start file"): the build
    /// takes a co-op mission's roster from its host's word to load (MCMPPrepareCoopMessage), the commander its scripts
    /// know as the player's with it. Beside an earlier build the host says neither, and each game goes by its own session.
    /// </summary>
    inline constexpr uint32_t CoopRoster = 4194304;
    /// <summary>
    /// The map's events bring artillery strikes or earthquakes (the workspace's SPEC-mission-events.md), which every
    /// game makes by itself as the event happens. An earlier game's script stops it at one.
    /// </summary>
    inline constexpr uint32_t Disasters = 8388608;
    /// <summary>
    /// The map's computer units have orders of the map editor's own that an earlier game doesn't play to their end
    /// (mission/MCOrdersScript.h): one withdraws off the map, which an earlier game's guests aren't told and keep seeing
    /// it; or a vehicle goes to a repair bay, where an earlier host mends none.
    /// </summary>
    inline constexpr uint32_t EditorOrders = 16777216;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): co-op on a fan campaign, its package laid over the game's data
    /// for the room (logistics/MCCoopPackages.h). A co-op room on one needs it with <see cref="Coop"/>: an earlier game
    /// plays co-op on its own data alone, so it's turned away at the door, told it's for CO-OP.
    /// </summary>
    inline constexpr uint32_t CoopPackages = 33554432;
    /// <summary>
    /// No map's need, nor a co-op room's (Port-only; the workspace's SPEC-coop.md, "Trades and ComStar"): the build has
    /// co-op's TRADE: its players' trades and ComStar's orders. In force in a planning whose every game has it.
    /// </summary>
    inline constexpr uint32_t CoopTrades = 67108864;
    /// <summary>
    /// No map's need: the build takes a strike a unit's script calls in a match as the unit's own (OB-332). A host calls
    /// none with an earlier build there, which would take one of the player's strikes for it, or show none.
    /// </summary>
    inline constexpr uint32_t UnitStrikes = 134217728;
    /// <summary>
    /// Every feature this build has that a map can need (each named in MCMatchFeatureNames); co-op is a room's, not a
    /// map's.
    /// </summary>
    inline constexpr uint32_t MapNeeds = ManyTurrets | RogueTurrets | ComputerUnits | ManyUnits | Renegades |
                                         MoreUnits | AlliedSide | WeatherPlay | NightLights | UnitOrders | Disasters |
                                         EditorOrders;
    /// <summary>
    /// Every feature this build has: a map's needs, co-op, REMATCH for every player, All tech, the MCO room's hand-over,
    /// its menus' start, a match's critical hits and ejections in order, co-op's changes, its teams by their slots,
    /// co-op's lances, its mission's roster, co-op's fan campaigns, its trades, and units' own strikes.
    /// </summary>
    inline constexpr uint32_t Supported = MapNeeds | Coop | CoopNumbers | CoopStates | RematchAll | AllTech |
                                          McoHandOn | FromMenus | HitsInOrder | CoopChanges | TeamsBySlots |
                                          CoopLances | CoopRoster | CoopPackages | CoopTrades | UnitStrikes;
    /// <summary>
    /// No map's need, nor a build's but a game's own: its room stays open from one match to the next, once everyone who
    /// starts the match says so (network/MCRoomEnd.h's KeepsRoom). Left out by a launcher's game, which ends after its
    /// match, and in MCO's match, whose room is MCO's (MCOwnFeatures): not in <see cref="Supported"/>.
    /// </summary>
    inline constexpr uint32_t KeepsRoom = 131072;
    /// <summary>Every feature this build knows of another's game, said by its own or not.</summary>
    inline constexpr uint32_t Known = Supported | KeepsRoom;
} // namespace MCMatchFeature

/// <summary>Port-only (Redux HD): a feature a map can need, as its room packet names it and as the menus name it.</summary>
struct MCMatchFeatureName
{
    uint32_t Bit = 0;
    /// <summary>Its word in a room packet's <c>Needs</c> ("ManyTurrets"), case aside.</summary>
    std::string_view Word;
    /// <summary>
    /// What a player sees of it, in a line naming what a game lacks ("THIS MATCH'S TURRETS"); features that look the
    /// same to a player share it, and a line names it once.
    /// </summary>
    std::string_view Shown;
    /// <summary>Whether <see cref="Shown"/> names a plural ("TURRETS need"; "WEATHER needs").</summary>
    bool Plural = true;
};

/// <summary>Port-only (Redux HD): every feature this build has, by its bit's order.</summary>
inline constexpr std::array MCMatchFeatureNames = {
    MCMatchFeatureName{.Bit = MCMatchFeature::ManyTurrets, .Word = "ManyTurrets", .Shown = "TURRETS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::RogueTurrets, .Word = "RogueTurrets", .Shown = "TURRETS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::ComputerUnits, .Word = "ComputerUnits", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::ManyUnits, .Word = "ManyUnits", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::Renegades, .Word = "Renegades", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::MoreUnits, .Word = "MoreUnits", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::AlliedSide, .Word = "AlliedSide", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::WeatherPlay, .Word = "WeatherPlay", .Shown = "WEATHER", .Plural = false},
    MCMatchFeatureName{.Bit = MCMatchFeature::NightLights, .Word = "NightLights", .Shown = "NIGHT", .Plural = false},
    MCMatchFeatureName{.Bit = MCMatchFeature::Coop, .Word = "Coop", .Shown = "CO-OP", .Plural = false},
    MCMatchFeatureName{.Bit = MCMatchFeature::UnitOrders, .Word = "UnitOrders", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::CoopNumbers, .Word = "CoopNumbers", .Shown = "CO-OP", .Plural = false},
    MCMatchFeatureName{.Bit = MCMatchFeature::AllTech, .Word = "AllTech", .Shown = "TECH BASE", .Plural = false},
    MCMatchFeatureName{.Bit = MCMatchFeature::CoopStates, .Word = "CoopStates", .Shown = "CO-OP", .Plural = false},
    MCMatchFeatureName{.Bit = MCMatchFeature::Disasters, .Word = "Disasters", .Shown = "DISASTERS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::EditorOrders, .Word = "EditorOrders", .Shown = "UNITS"},
    MCMatchFeatureName{.Bit = MCMatchFeature::CoopPackages, .Word = "CoopPackages", .Shown = "CO-OP", .Plural = false},
};

/// <summary>Port-only (Redux HD): what a co-op room needs of every game: co-op and what it relies on.</summary>
inline constexpr uint32_t MCCoopNeeds =
    MCMatchFeature::Coop | MCMatchFeature::CoopRelies | MCMatchFeature::CoopNumbers | MCMatchFeature::CoopStates;

/// <summary>Port-only (Redux HD): what a co-op room on a fan campaign needs of every game: the campaigns' packages too.</summary>
inline constexpr uint32_t MCCoopPackageNeeds = MCCoopNeeds | MCMatchFeature::CoopPackages;

/// <summary>Port-only (Redux HD): what a map needs of every game in its room (its room packet's <c>Needs</c>).</summary>
struct MCMatchNeeds
{
    /// <summary>The features this build knows (MCMatchFeature bits).</summary>
    uint32_t Features = 0;
    /// <summary>Its words this build doesn't know (a later build's features): this build can't play the map.</summary>
    std::vector<std::string> Unknown;

    /// <summary>Whether this build can play the map: it knows every feature it needs.</summary>
    bool Playable() const { return Unknown.empty(); }

    bool operator==(const MCMatchNeeds&) const = default;
};

/// <summary>The key in a room packet's [Multiplayer] block that says what its map needs (<see cref="MCMatchNeedsOf"/>).</summary>
inline constexpr std::string_view MCMatchNeedsKey = "Needs";

/// <summary>
/// Port-only (Redux HD): what <paramref name="words"/> (a room packet's <c>Needs</c>: feature words between blanks or
/// commas, case aside) say a map needs.
/// </summary>
MCMatchNeeds MCMatchNeedsOf(std::string_view words);

/// <summary>"BOB", "BOB AND ANN", "BOB, ANN AND SALLY": <paramref name="names"/> as a line names them.</summary>
std::string MCNamesJoined(std::span<const std::string> names);

/// <summary>
/// Port-only (Redux HD): what players see of <paramref name="features"/>, a row each (MCMatchFeatureName::Shown, each
/// once, in the features' order: "TURRETS", "UNITS"); none for none. Each names a plural ("TURRETS need"). With
/// MCMatchFeature::Coop among them, its row names what co-op relies on too (MCMatchFeature::CoopRelies): "CO-OP".
/// </summary>
std::vector<std::string> MCFeatureRows(uint32_t features);

/// <summary>
/// Port-only (Redux HD): <see cref="MCFeatureRows"/> joined as a line names them ("TURRETS AND UNITS"); empty for none.
/// </summary>
std::string MCFeaturesShown(uint32_t features);

/// <summary>Port-only (Redux HD): whether <paramref name="row"/> is a feature's (<see cref="MCFeatureRows"/>).</summary>
bool MCIsFeatureRow(std::string_view row);

/// <summary>
/// Port-only (Redux HD): whether <paramref name="row"/> is a feature's that names a plural (MCMatchFeatureName::Plural:
/// "TURRETS need"); a row that isn't a feature's, or names one thing ("WEATHER needs"), isn't.
/// </summary>
bool MCIsPluralRow(std::string_view row);

/// <summary>
/// Port-only (Redux HD): <paramref name="features"/> as a room packet's <c>Needs</c> says them, each word once, in the
/// bits' order, between blanks ("ManyTurrets WeatherPlay"); empty for none. A bit this build has no word for is left out.
/// </summary>
std::string MCNeedsWords(uint32_t features);

/// <summary>
/// Port-only (Redux HD): what a map set in weather that isn't clear (<paramref name="clear"/> not), at night
/// (<paramref name="night"/>), needs of every game: the weather's play, the night lights. Dusk needs nothing: its sight
/// is in the map's own data, which every game plays.
/// </summary>
constexpr uint32_t MCEnvironmentNeeds(bool clear, bool night)
{
    return (clear ? 0 : MCMatchFeature::WeatherPlay) | (night ? MCMatchFeature::NightLights : 0);
}

/// <summary>
/// Port-only (Redux HD): the alignment of the Renegades' side (MCMatchFeature::RogueTurrets for its turrets,
/// MCMatchFeature::Renegades for its units and team), a script's <c>objectChangeSides(part, 3)</c>: 1 is the Inner
/// Sphere's, -1 the Clans', 0 no side's. Two or more from both teams' alignments, so 1998's rules that take a gap under
/// 2 for friends (a turret's targets, a pilot's alarms) take it for both teams' enemy, and both teams for its; each
/// team's sensors see it (the allied contact list, as no side's), and its enemy contacts count it (MCTeam::GetContacts).
/// </summary>
inline constexpr int32_t MCRenegadesAlignment = 3;

/// <summary>
/// The third side's name where its mission names none (MCThirdSide::Name): what players see of it, its line on a
/// match's results, the cursor's owner line.
/// </summary>
inline constexpr std::string_view MCRenegadesName = "Renegades";

/// <summary>
/// Port-only (Redux HD): a match map's third side's keys in its mission's [Teams] block: its name
/// (<c>st ThirdSide = "Pirates"</c>; Renegades when missing), and the team it fights alongside
/// (<c>st ThirdSideAlly = "Team 1"</c> or <c>"Team 2"</c>; missing, both teams' enemy). Every game reads them from the
/// mission, which the room's data check has made the same in each.
/// </summary>
inline constexpr std::string_view MCThirdSideKey = "ThirdSide";
inline constexpr std::string_view MCThirdSideAllyKey = "ThirdSideAlly";

/// <summary>
/// Port-only (Redux HD): <c>ThirdSideAlly</c>'s words, by the team they name: the room's Team 1 (the Inner Sphere's,
/// team 0) and Team 2 (the Clans', team 1).
/// </summary>
inline constexpr std::array<std::string_view, 2> MCThirdSideAllies = {"Team 1", "Team 2"};

/// <summary>
/// Port-only (Redux HD): a match map's third side (MCMatchFeature::Renegades), as its mission's [Teams] block says: its
/// name and whom it fights.
/// </summary>
struct MCThirdSide
{
    std::string Name = std::string(MCRenegadesName);
    /// <summary>
    /// The team it fights alongside (MCMatchFeature::AlliedSide): 0 the Inner Sphere's (the room's Team 1), 1 the Clans'
    /// (Team 2); none, both teams' enemy.
    /// </summary>
    std::optional<int32_t> Ally;

    /// <summary>
    /// The side its units, turrets and structures (a script's side 3) play on: MCRenegadesAlignment as both teams'
    /// enemy, its ally's (1 the Inner Sphere's, -1 the Clans') alongside one.
    /// </summary>
    int32_t Alignment() const;

    bool operator==(const MCThirdSide&) const = default;
};

/// <summary>
/// Port-only (Redux HD): the team <paramref name="word"/> (a mission's <c>ThirdSideAlly</c>, case and blanks around it
/// aside) names: 0 for "Team 1", 1 for "Team 2"; none for any other word.
/// </summary>
std::optional<int32_t> MCThirdSideAllyOf(std::string_view word);

/// <summary>
/// Port-only (Redux HD): whether alignments <paramref name="a"/> and <paramref name="b"/> are enemies: both on a side
/// (no side's, 0, is no one's enemy) and two or more apart, as 1998's rules take a gap under 2 for friends. The Inner
/// Sphere (1) and the Clans (-1) are each other's; the Renegades (MCRenegadesAlignment) both teams'.
/// </summary>
constexpr bool MCAtWar(int32_t a, int32_t b)
{
    constexpr int32_t FriendsWithin = 2;
    return a != 0 && b != 0 && (a > b ? a - b : b - a) >= FriendsWithin;
}
