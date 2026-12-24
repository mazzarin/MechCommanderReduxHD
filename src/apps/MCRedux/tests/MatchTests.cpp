#include "stdafx.h"
#include "MCTest.h"
#include "MCMenusPictures.h"
#include "MCScratchFolder.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCFakeReports.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "gui/MCGuiChatWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiStartup.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGamePaths.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCMatchComputerUnits.h"
#include "main/MCMissionGlobals.h"
#include "main/MCPrefs.h"
#include "mission/MCMission.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCScenario.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapPacket.h"
#include "network/MCMapSettings.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRoomEnd.h"
#include "object/MCBattleMech.h"
#include "object/MCTreeBuilding.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "object/MCObjectList.h"
#include "object/MCTreeBuildingType.h"
#include "object/MCForces.h"
#include "object/MCGroupMoves.h"
#include "object/MCGameObject.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCTurret.h"
#include "object/MCTurretType.h"
#include "object/MCWeaponShotInfo.h"
#include "platform/MCFileSystem.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCWeather.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfx.h"

// A LAN match between two games, each a process of its own, on the loopback: the room, the load, a minute's battle, the
// results and the way back. The other tests of a match have one game, and a guest of the tests' own that plays none.

namespace
{
    /// <summary>The test's own options: the guest's role (the folder the two games share), another map than the default
    /// and another port (runs beside each other: the workspace's tools/fan-maps/match_test.py), and how many 'Mechs each
    /// player fields (a map whose own units outgun the default's two).</summary>
    constexpr std::string_view GuestFolderOption = "match-guest-folder";
    /// <summary>Which of a three-game test's guests this game is: its player's name (ANN without it).</summary>
    constexpr std::string_view GuestNameOption = "match-guest-name";
    constexpr std::string_view MapOption = "match-map";
    constexpr std::string_view PortOption = "match-port";
    constexpr std::string_view MechsOption = "match-mechs";
    constexpr std::string_view DefaultMap = "ARENA";
    constexpr std::string_view DefaultPort = "29031";

    /// <summary>Port-only (Redux HD): the matches' BETTER PATHFINDING: the host's PREFS setting, on as players have it;
    /// the guest's stays off.</summary>
    constexpr bool HostsBetterPathfinding = true;
    constexpr std::string_view HostName = "BOB";
    constexpr std::string_view GuestName = "ANN";
    constexpr std::string_view GameName = "Two games";
    /// <summary>A name's trade mark sign as the network gives it (UTF-8), and as the game fonts list it.</summary>
    constexpr std::string_view TradeMarkUtf8 = "\xe2\x84\xa2";
    constexpr std::string_view TradeMarkByte = "\x99";

    /// <summary>The files the two games signal by: the host's room is open; its test has ended; where the guest's game has
    /// the units after the battle; its results' players by kills.</summary>
    constexpr std::string_view HostingSignal = "hosting";
    constexpr std::string_view HostEndedSignal = "host-ended";
    constexpr std::string_view GuestUnitsFile = "guest-units";
    /// <summary>What stands, burns down and is wrecked in the guest's game (Buildings).</summary>
    constexpr std::string_view GuestBuildingsFile = "guest-buildings";
    constexpr std::string_view GuestPlacesFile = "guest-places";
    /// <summary>What the guest's game saw the map's computer units do (MCComputerWatch).</summary>
    constexpr std::string_view GuestComputerFile = "guest-computer";
    /// <summary>Whom the guest's game saw the turrets and the Renegades' guards fire at (MCRenegadesWatch).</summary>
    constexpr std::string_view GuestRenegadesFile = "guest-renegades";
    /// <summary>The guest's game is in the battle, its chat window there to take the host's lines.</summary>
    constexpr std::string_view GuestInBattleSignal = "guest-in-battle";

    /// <summary>
    /// The battle's chat: the host's lines, then the guest's, long enough that the window's first lines scroll off its
    /// top. What both games' windows then hold, recorded on personal cacbd876 (the battle model's proof).
    /// </summary>
    constexpr auto HostChat = std::to_array<std::string_view>({
        "Moving up the east ridge with both lances now.",
        "Their Atlas is holding the bridge, watch your flank.",
        "Calling a strike on the bridge in ten seconds.",
        "Pull back to the trees if your armor gets thin.",
        "Two of theirs are down, the rest are falling back.",
        "Hold the river crossing until I say otherwise.",
    });
    constexpr auto GuestChat = std::to_array<std::string_view>({
        "Copy that, I see your lances on the ridge line.",
        "My scouts have eyes on the bridge and the Atlas.",
        "Strike is clear, my units are well behind it.",
        "Falling back to the trees, the Hunchback is hurt.",
        "Their last mech is running for the dropship.",
        "Good match, see you in the next room.",
    });
    constexpr uint64_t RecordedChat = 0x253bb0e3eddeb60c;

    /// <summary>Port-only (Redux HD): a frame long enough for a match to be reported (two minutes' play or more).</summary>
    constexpr double ReportedPlayMilliseconds = 130'000.0;

    /// <summary>The battle's length, and its first part, the units only sent forward, in the match's seconds.</summary>
    constexpr float BattleSeconds = 60.0f;
    constexpr float AdvanceSeconds = 10.0f;
    /// <summary>An attack's fire range as a click gives it: each unit's own best (MCTacOrderAttackParams::Range).</summary>
    constexpr int32_t OptimalRange = -4;
    /// <summary>How long the units have to stand still once stopped, in the match's seconds: past what one game's match
    /// may be behind the other's.</summary>
    constexpr float StandingSeconds = 10.0f;
    /// <summary>How long the mission's script has to end the match once a side is gone, in the match's seconds.</summary>
    constexpr float ScriptEndSeconds = 30.0f;
    /// <summary>The shots that destroy a unit at the match's end: nearly the most a shot carries (255), and more of them
    /// than any 'Mech stands.</summary>
    constexpr float ShotDamage = 250.0f;
    constexpr int32_t MostShots = 8;
    /// <summary>
    /// How far apart the two games may have a map's computer unit that is still on the move when both look, in tiles:
    /// the guest sees the server's units a mover update late.
    /// </summary>
    constexpr float MovingApartTiles = 4.0f;
    /// <summary>The window --shots draws the briefing at.</summary>
    constexpr MCMenusPictures::MCWindowSize ShotWindow{1920, 1080};
    /// <summary>The 'Mechs each player buys and drops, unless --match-mechs says otherwise.</summary>
    constexpr size_t Mechs = 2;

    /// <summary>
    /// The number the option <paramref name="name"/> gives, from <paramref name="least"/> to <paramref name="most"/>; none
    /// when not given.
    /// </summary>
    std::optional<int32_t> NumberOption(std::string_view name, int32_t least, int32_t most)
    {
        const std::optional<std::string_view> given = MCTest::Option(name);

        if (!given.has_value())
        {
            return std::nullopt;
        }

        int32_t number = 0;
        const auto [end, error] = std::from_chars(given->data(), given->data() + given->size(), number);

        if (error != std::errc() || end != given->data() + given->size() || number < least || number > most)
        {
            FAIL(std::format("--{} takes {} to {}, not \"{}\"", name, least, most, *given));
        }

        return number;
    }

    /// <summary>The 'Mechs each player buys and drops: --match-mechs (1 to a drop zone's 4), else <see cref="Mechs"/>.</summary>
    size_t MechsFielded()
    {
        constexpr int32_t MostMechs = 4;
        return static_cast<size_t>(NumberOption(MechsOption, 1, MostMechs).value_or(static_cast<int32_t>(Mechs)));
    }

    /// <summary>The match's players: the host and the guest.</summary>
    constexpr size_t Players = 2;

    using MCTwoGames::Heard;
    using MCTwoGames::HostEnded;
    using MCTwoGames::Say;

    /// <summary>A match's result with neither side the winner (MCMissionEnd).</summary>
    constexpr uint32_t BothSidesLost = 3;
    /// <summary>A match's result with the Clan (team 2, the guest's) the winner.</summary>
    constexpr uint32_t ClanWon = 2;

    /// <summary>
    /// Port-only (Redux HD): the Starbase's hold (SPEC-starbase-hold.md) played in place of the minute's battle, to the
    /// time limit this gives in the match's seconds, in place of the map's twenty minutes:
    /// <c>--match-map STARBASE --match-hold 480</c>.
    /// </summary>
    constexpr std::string_view HoldOption = "match-hold";
    /// <summary>The Starbase's own time limit (its mission's TimeLeft), in seconds.</summary>
    constexpr int32_t StarbaseLimit = 1200;

    /// <summary>
    /// Port-only (Redux HD): a match map's third side (SPEC-editor.md, "The third side") played on a map the test makes
    /// from the --match-map's (MCThirdSideMap; not game data): <c>--match-map STARBASE --match-third-side team1</c> its
    /// side alongside Team 1, <c>team2</c> alongside Team 2, <c>enemy</c> both teams' enemy, each under a name of its own.
    /// </summary>
    constexpr std::string_view ThirdSideOption = "match-third-side";

    /// <summary>Port-only (Redux HD): a third side as a match plays it: its run's word, its name, and its ally.</summary>
    struct MCThirdSideRun
    {
        std::string_view Word;
        std::string_view Name;
        /// <summary>The team it fights alongside (the mission's ThirdSideAlly): 0 Team 1's, 1 Team 2's; none, both's enemy.</summary>
        std::optional<int32_t> Ally;
    };

    /// <summary>Port-only (Redux HD): --match-third-side's runs.</summary>
    constexpr std::array<MCThirdSideRun, 3> ThirdSideRuns = {{
        {.Word = "enemy", .Name = "Pirates", .Ally = std::nullopt},
        {.Word = "team1", .Name = "Star League Guard", .Ally = 0},
        {.Word = "team2", .Name = "Mercenaries", .Ally = 1},
    }};

    /// <summary>Port-only (Redux HD): the room packet and mission the test makes, by name (in each game's user folder).</summary>
    constexpr std::string_view ThirdSideMapName = "THIRDSD";

    /// <summary>Port-only (Redux HD): the run --match-third-side asks for; none without it.</summary>
    std::optional<MCThirdSideRun> ThirdSideRun()
    {
        const std::optional<std::string_view> word = MCTest::Option(ThirdSideOption);

        if (!word.has_value())
        {
            return std::nullopt;
        }

        const auto run = std::ranges::find(ThirdSideRuns, *word, &MCThirdSideRun::Word);

        if (run == ThirdSideRuns.end())
        {
            FAIL(std::format("--{} takes enemy, team1 or team2, not \"{}\"", ThirdSideOption, *word));
        }

        return *run;
    }

    /// <summary>
    /// Port-only (Redux HD): the orders the third side's map gives its first unit in play, as the map editor saves a
    /// unit's orders: the editor's patrol brain, and its section of the map's brain parameter file (named after the map,
    /// as the editor names it): the engage radius, run, the tactic and move and fire in cells 2, 9, 28 and 31, a path
    /// from where it stands to a point <see cref="PatrolReach"/> east, back and forth from the match's start.
    /// </summary>
    constexpr std::string_view OrdersBrain = "DredPatrol01";
    constexpr std::string_view OrdersFileSuffix = "Params";
    constexpr float PatrolEngageRadius = 300.0f;
    constexpr int32_t PatrolRun = 1;
    constexpr int32_t PatrolTactic = 0;
    constexpr int32_t PatrolMoveAndFire = 1;
    constexpr float PatrolReach = 400.0f;
    /// <summary>The brain cells the orders set (UnitBrainWrite.cpp's).</summary>
    constexpr int32_t EngageRadiusCell = 2;
    constexpr int32_t RunCell = 9;
    constexpr int32_t TacticCell = 28;
    constexpr int32_t MoveAndFireCell = 31;

    /// <summary>Port-only (Redux HD): the patrol orders (<see cref="OrdersBrain"/>) of a unit standing at <paramref name="at"/>.</summary>
    MCBrainParameters PatrolOrders(const std::array<float, 3>& at)
    {
        constexpr int32_t Points = 2;
        return {.Cells = {{.Cell = EngageRadiusCell, .Value = PatrolEngageRadius},
                          {.Cell = RunCell, .Value = PatrolRun},
                          {.Cell = TacticCell, .Value = PatrolTactic},
                          {.Cell = MoveAndFireCell, .Value = PatrolMoveAndFire}},
                .Statics = {{.Name = "Path1", .Value = std::vector<float>{at[0], at[1], at[0] + PatrolReach, at[1]}},
                            {.Name = "NumPoints", .Value = Points},
                            {.Name = "StartTime", .Value = 0}}};
    }

    /// <summary>
    /// Port-only (Redux HD): <paramref name="fit"/> (a mission's text) with pilot <paramref name="pilot"/>'s brain
    /// <paramref name="brain"/>.
    /// </summary>
    std::string WithPilotBrain(std::string fit, uint32_t pilot, std::string_view brain)
    {
        const size_t block = fit.find(std::format("[Warrior{}]", pilot));
        REQUIRE(block != std::string::npos);
        const size_t line = fit.find("st Brain", block);
        REQUIRE(line != std::string::npos);
        const size_t open = fit.find('"', line);
        const size_t close = open != std::string::npos ? fit.find('"', open + 1) : std::string::npos;
        REQUIRE(close != std::string::npos);
        fit.replace(open + 1, close - open - 1, brain);
        return fit;
    }

    /// <summary>
    /// Port-only (Redux HD): what map <paramref name="mission"/> (its mission file) holds, as the map editor works it out
    /// from the map it saves (network/MCMapNeeds.h): its computer units and those on the third side (MCReadComputerUnits),
    /// whom the side fights (<paramref name="ally"/>), its weather and time of day (MCMissionSettingsOf). Its turrets the
    /// test can't count (they are its map's objects, which only a load reads): as the room packet it was made from says
    /// of them (<paramref name="needs"/>), past 1998's 64 for ManyTurrets, one on the third side for RogueTurrets.
    /// </summary>
    MCMapContents ThirdSideMapContents(MCFitIniFile& mission, std::optional<int32_t> ally, uint32_t needs)
    {
        constexpr size_t ThirdSide = 2;
        static_assert(MCComputerUnits::TeamIds[ThirdSide] == MCForces::RenegadesId);
        const MCComputerUnits units = MCReadComputerUnits(mission);
        const MCMissionSettings own = MCMissionSettingsOf(mission);
        return {.Turrets = (needs & MCMatchFeature::ManyTurrets) != 0 ? MCMapLimit::Turrets1998 + 1 : 0,
                .ThirdSideBuildings = (needs & MCMatchFeature::RogueTurrets) != 0 ? 1 : 0,
                .Units = static_cast<int32_t>(units.Units.size()),
                .ThirdSideUnits = static_cast<int32_t>(
                    std::ranges::count(units.Units, static_cast<int32_t>(ThirdSide), &MCComputerUnit::Side)),
                .ThirdSideAlly = ally,
                .ClearWeather = own.Weather == MCWeatherKind::Clear,
                .Night = own.TimeOfDay == MCTimeOfDay::Night};
    }

    /// <summary>
    /// Port-only (Redux HD): a third side's map the test makes in this game's user folder from a map's own
    /// (<paramref name="from"/>, read as the game reads it), as the map editor will save it: its mission with the third
    /// side's lines in its [Teams] block (MCThirdSideLines: the side's name and, alongside a team, its ally), its first
    /// unit in play on patrol (PatrolOrders, in the map's brain parameter file, which the mission names); its room
    /// packet naming that mission, with what the map needs worked out from what it holds (MCMapNeedsOf: AlliedSide too
    /// alongside a team) and its time limit, the mission's, in the room packet's keys (MCRoomPacketWithKeys). Each game
    /// of the match makes the same. Gone when the test ends.
    /// </summary>
    class MCThirdSideMap
    {
        /// <summary>A file the map makes in the user folder, gone with it (made or not: a failed making leaves none).</summary>
        struct MCMadeFile
        {
            std::string Path;

            ~MCMadeFile() { MCFileSystem::RemoveFile(Path); }
        };

    public:
        MCThirdSideMap(std::string_view from, const MCThirdSideRun& run)
            : _Room{GamePath(SavePath, ThirdSideMapName, ".mpk")}
            , _Mission{GamePath(MissionPath, ThirdSideMapName, ".fit")}
            , _Orders{GamePath(WarriorPath, OrdersFileName(), ".fit")}
        {
            // The room packet, its first packet naming the made mission (written first) with the keys of what the
            // mission holds.
            std::string mission;
            MCComputerUnit patrol;
            MCMapContents contents;
            MCMapPacketKeys keys;
            MCTestGame::CopyRoomPacket(
                GamePath(SavePath, from, ".mpk"), _Room.Path,
                [&](std::string text)
                {
                    mission = MCTestGame::FitText(text, MCMissionNameKey);
                    const MCMatchNeeds fromNeeds = MCMatchNeedsOf(MCTestGame::FitText(text, MCMatchNeedsKey));
                    REQUIRE(fromNeeds.Playable());
                    patrol = MakeMission(mission, run);
                    MCFitIniFile made;
                    REQUIRE_EQ(made.Open(_Mission.Path), 0);
                    contents = ThirdSideMapContents(made, run.Ally, fromNeeds.Features);
                    keys = {.Needs = MCNeedsWords(MCMapNeedsOf(contents)),
                            .MissionTime = MCMissionSettingsOf(made).Seconds};
                    made.Close();
                    return MCRoomPacketWithKeys(
                        MCTestGame::WithFitText(std::move(text), MCMissionNameKey, ThirdSideMapName), keys);
                });
            std::cout << std::format("  made {} from {}'s mission {}: the third side \"{}\"{}; {} units, {} on the "
                                     "third side; needs \"{}\"\n",
                                     ThirdSideMapName, from, mission, run.Name,
                                     run.Ally.has_value() ? std::format(" alongside team {}", *run.Ally + 1) : "",
                                     contents.Units, contents.ThirdSideUnits, keys.Needs);
            std::cout << std::format(
                "  its pilot {}'s unit ({}) at ({:.0f}, {:.0f}) on patrol {:.0f} east, its orders in {}\n",
                patrol.Part.Pilot, patrol.Part.ProfileName, patrol.Part.Position[0], patrol.Part.Position[1],
                PatrolReach, _Orders.Path);
        }

        MCThirdSideMap(const MCThirdSideMap&) = delete;
        MCThirdSideMap& operator=(const MCThirdSideMap&) = delete;

    private:
        /// <summary>
        /// Writes the map's mission, made from <paramref name="mission"/>'s: its [Teams] block with the third side's
        /// lines, its first unit in play on patrol (its pilot's brain the editor's, its orders in the map's own file).
        /// </summary>
        /// <returns>The unit on patrol.</returns>
        MCComputerUnit MakeMission(std::string_view mission, const MCThirdSideRun& run) const
        {
            // The mission, its [Teams] block with the third side's lines.
            MCFile source;
            REQUIRE_EQ(source.Open(GamePath(MissionPath, mission, ".fit")), 0);
            std::vector<uint8_t> bytes(source.GetLength());
            REQUIRE_EQ(source.Read(bytes), static_cast<int32_t>(bytes.size()));
            source.Close();
            std::string fit(bytes.begin(), bytes.end());
            const size_t teams = fit.find("[Teams]");
            REQUIRE(teams != std::string::npos);
            const size_t after = fit.find('\n', teams);
            REQUIRE(after != std::string::npos);
            std::string lines;

            for (const std::string& line :
                 MCThirdSideLines(MCThirdSide{.Name = std::string(run.Name), .Ally = run.Ally}))
            {
                lines += std::format("{}\r\n", line);
            }

            fit.insert(after + 1, lines);

            // Its first unit in play on patrol: its pilot's brain the editor's, and its orders in the map's own file.
            MCFitIniFile sourceMission;
            REQUIRE_EQ(sourceMission.Open(GamePath(MissionPath, mission, ".fit")), 0);
            const MCComputerUnits units = MCReadComputerUnits(sourceMission);
            sourceMission.Close();
            const auto patrol =
                std::ranges::find_if(units.Units, [](const MCComputerUnit& unit) { return unit.Part.Exists != 0; });
            REQUIRE(patrol != units.Units.end());
            REQUIRE(!fit.contains("BrainParameterFile"));
            fit = WithPilotBrain(std::move(fit), patrol->Part.Pilot, OrdersBrain);
            const size_t warriors = fit.find("[Warriors]");
            REQUIRE(warriors != std::string::npos);
            const size_t warriorsEnd = fit.find('\n', warriors);
            REQUIRE(warriorsEnd != std::string::npos);
            fit.insert(warriorsEnd + 1, std::format("st BrainParameterFile = \"{}\"\r\n", OrdersFileName()));
            const std::string orders = std::format(
                "FITini\n{}FITend\n", MCBrainParametersText(PatrolOrders(patrol->Part.Position), patrol->Part.Pilot));
            MCFile ordersFile;
            REQUIRE_EQ(ordersFile.Create(_Orders.Path), 0);
            REQUIRE_EQ(ordersFile.Write(std::span(reinterpret_cast<const uint8_t*>(orders.data()), orders.size())),
                       static_cast<int32_t>(orders.size()));
            ordersFile.Close();
            MCFile written;
            REQUIRE_EQ(written.Create(_Mission.Path), 0);
            REQUIRE_EQ(written.Write(std::span(reinterpret_cast<const uint8_t*>(fit.data()), fit.size())),
                       static_cast<int32_t>(fit.size()));
            written.Close();
            return *patrol;
        }

        /// <summary>The map's brain parameter file, named after it, as the editor names a mission's.</summary>
        static std::string OrdersFileName() { return std::format("{}{}", ThirdSideMapName, OrdersFileSuffix); }

        MCMadeFile _Room;
        MCMadeFile _Mission;
        MCMadeFile _Orders;
    };

    /// <summary>
    /// Port-only (Redux HD): the third side's map this game plays, made for --match-third-side from --match-map's (which
    /// it needs) and gone when <paramref name="made"/> is; none without the option.
    /// </summary>
    void MakeThirdSideMap(std::optional<MCThirdSideMap>& made)
    {
        if (const std::optional<MCThirdSideRun> run = ThirdSideRun(); run.has_value())
        {
            const std::optional<std::string_view> from = MCTest::Option(MapOption);
            REQUIRE(from.has_value());
            made.emplace(*from, *run);
        }
    }

    /// <summary>
    /// The landing pad's air control tower, where the Starbase's script finds it (getTerrainObjectPartId(41,141)), and the
    /// pad's middle, which its garrison guards and the alarm and the waves walk to, in world units.
    /// </summary>
    constexpr float TowerX = -2368.0f;
    constexpr float TowerY = 6720.0f;
    constexpr float PadX = -1858.0f;
    constexpr float PadY = 6259.0f;
    /// <summary>The teams' sides: the host's (team 1, the Inner Sphere) and the guest's (team 2, the Clan).</summary>
    constexpr int32_t HostSide = 1;
    constexpr int32_t GuestSide = -1;
    /// <summary>
    /// The brains (their MechWarriors' "Brain") of the Renegades' groups the hold is about: the pad's garrison, the
    /// patrols at the teams' landings (four groups, their brains' names so begun: the map's own copies of m0506's, as all
    /// its Renegades' brains focusing their fire, SPEC-unit-ai.md 2c), the three groups the alarm sends to the pad, and
    /// the two waves.
    /// </summary>
    constexpr std::string_view GarrisonBrain = "sbpad";
    constexpr std::string_view PatrolBrain = "sbpat";
    constexpr std::array<std::string_view, 3> AlarmBrains = {"sbveh", "sbgate", "sbnorth"};
    constexpr std::string_view WaveBrain = "sbwave";
    /// <summary>The 'Mechs in each of the two waves.</summary>
    constexpr size_t WaveUnits = 4;
    /// <summary>The script's lines on the chat page: a team took the tower (its own, the other's); a wave comes.</summary>
    constexpr std::string_view OursLine = "Your team holds the tower.";
    constexpr std::string_view TheirsLine = "The enemy holds the tower.";
    constexpr std::string_view WaveLine = "Renegade reinforcements head for the tower.";
    /// <summary>
    /// How far from the tower a team's 'Mechs are set down to capture it: on the pad past its walled yard (about 90
    /// meters out on the line to the pad's middle), so a capture walks in through the yard's gap to end 30 meters from
    /// it. The spacing between units set down, and the step out from a spot that isn't open ground, in meters.
    /// </summary>
    constexpr float CapturersMeters = 100.0f;
    constexpr float AbreastMeters = 20.0f;
    constexpr float OpenStepMeters = 5.0f;
    /// <summary>
    /// A guard blocking a capture is set down at this share of the range a guard blocks within: in the tower's yard.
    /// </summary>
    constexpr float GuardShare = 0.5f;
    /// <summary>
    /// How long a capture order is watched being refused, in the match's seconds: a refusal is the order's own (as it's
    /// given), and the guard fires at the capturers meanwhile.
    /// </summary>
    constexpr float RefusedSeconds = 3.0f;
    /// <summary>
    /// The hold's signals: the host's word that the guest's 'Mechs stand by the tower, to order its capture (the first
    /// try a guard blocks, the second goes through), and the guest's that it has; the try's number follows.
    /// </summary>
    constexpr std::string_view HoldCaptureSignal = "hold-capture-";
    constexpr std::string_view HoldOrderedSignal = "hold-ordered-";
    constexpr int32_t BlockedTry = 1;
    constexpr int32_t ClearTry = 2;

    /// <summary>Whether <paramref name="mover"/> is one of the map's computer units (its commander no player's).</summary>
    bool IsComputerUnit(MCMover& mover)
    {
        return !MCForces::IsPlayerCommander(mover.GetCommanderId());
    }

    /// <summary>The match's computer units, in the roster's order.</summary>
    std::vector<std::shared_ptr<MCMover>> ComputerUnits()
    {
        std::vector<std::shared_ptr<MCMover>> units;

        for (int32_t i = 0; i < MultiPlayer()->NumMovers; ++i)
        {
            if (const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(i);
                mover != nullptr && IsComputerUnit(*mover))
            {
                units.push_back(mover);
            }
        }

        return units;
    }

    /// <summary>The sides a shot's shooter and target are counted by: the two teams', the Renegades', and anything else.</summary>
    constexpr std::array<int32_t, 3> ShotSides = {1, -1, MCRenegadesAlignment};
    constexpr size_t InnerSphereShots = 0;
    constexpr size_t ClanShots = 1;
    constexpr size_t RenegadeShots = 2;
    constexpr size_t OtherSide = ShotSides.size();
    constexpr size_t ShotSideCount = ShotSides.size() + 1;
    static_assert(ShotSides[InnerSphereShots] == 1 && ShotSides[ClanShots] == -1 &&
                  ShotSides[RenegadeShots] == MCRenegadesAlignment);

    /// <summary>The index in <see cref="ShotSides"/> of <paramref name="object"/>'s side; <see cref="OtherSide"/> for none.</summary>
    size_t ShotSideOf(const std::shared_ptr<MCGameObject>& object)
    {
        if (object == nullptr)
        {
            return OtherSide;
        }

        const auto side = std::ranges::find(ShotSides, object->GetAlignment());
        return side != ShotSides.end() ? static_cast<size_t>(std::distance(ShotSides.begin(), side)) : OtherSide;
    }

    /// <summary>
    /// Port-only (Redux HD): whom a game sees shot at, on a map with the Renegades (MCMatchFeature::Renegades), frame by
    /// frame from the battle's start: each turret's shots (its weapon's recycle started) by the turret's side and its
    /// target's, and the Renegades' guards' (their pilots' last targets), by their target's side.
    /// </summary>
    struct MCRenegadesWatch
    {
        bool Watching = false;
        std::map<int32_t, float> TurretReady;
        std::array<std::array<int32_t, ShotSideCount>, ShotSideCount> TurretShots{};
        std::array<int32_t, ShotSideCount> GuardShots{};

        void Begin()
        {
            // Port-only (Redux HD): a map's third side, whichever team it fights alongside.
            Watching = MCMatchHas(MCMatchFeature::Renegades);
            Look(false);
        }

        void Look(bool count)
        {
            if (!Watching)
            {
                return;
            }

            for (int32_t i = 0; i < MultiPlayer()->NumTurrets; ++i)
            {
                const std::shared_ptr<MCTurret> turret = MultiPlayer()->RosterTurret(i);

                if (turret == nullptr)
                {
                    continue;
                }

                float& seen = TurretReady[turret->PartId];

                if (count && turret->ReadyTime != seen)
                {
                    ++TurretShots[ShotSideOf(turret)][ShotSideOf(LockObject(turret->Target))];
                }

                seen = turret->ReadyTime;
            }
        }

        /// <summary>
        /// A guard of the map's third side (<paramref name="unit"/>: its commander's) fired: counted by its pilot's last
        /// target.
        /// </summary>
        void GuardFired(MCMover& unit)
        {
            if (Watching && unit.GetCommanderId() == MCForces::RenegadesCommander)
            {
                const std::shared_ptr<MCMechWarrior> pilot = unit.GetPilot();
                ++GuardShots[ShotSideOf(pilot != nullptr ? LockObject(pilot->LastTarget) : nullptr)];
            }
        }

        std::string Said() const
        {
            std::string said;

            for (const std::array<int32_t, ShotSideCount>& row : TurretShots)
            {
                for (const int32_t shots : row)
                {
                    said += std::format("{} ", shots);
                }
            }

            for (const int32_t shots : GuardShots)
            {
                said += std::format("{} ", shots);
            }

            return said;
        }

        std::string Described() const
        {
            const auto at = [](const std::array<int32_t, ShotSideCount>& row)
            {
                return std::format("{} at the Inner Sphere's, {} at the Clans', {} at the Renegades', {} at none",
                                   row[InnerSphereShots], row[ClanShots], row[RenegadeShots], row[OtherSide]);
            };

            return std::format("turrets of the Inner Sphere: {}; of the Clans: {}; of the Renegades: {}; the "
                               "Renegades' guards: {}",
                               at(TurretShots[InnerSphereShots]), at(TurretShots[ClanShots]),
                               at(TurretShots[RenegadeShots]), at(GuardShots));
        }
    };

    MCRenegadesWatch RenegadesWatch;

    /// <summary>
    /// Port-only (Redux HD): whether the match's map has the Renegades (MCMatchFeature::Renegades), its third side both
    /// teams' enemy.
    /// </summary>
    bool RenegadesMatch = false;

    /// <summary>Port-only (Redux HD): the name of the match's map's third side, as this game loaded it; none without one.</summary>
    std::optional<std::string> ThirdSideShown;

    /// <summary>
    /// Port-only (Redux HD): how long a turret holds its aim before a turret update surely carries it (two of a LAN
    /// match's 0.5 s apart, and more), in the match's seconds.
    /// </summary>
    constexpr float AimHeldSeconds = 2.0f;
    /// <summary>
    /// Port-only (Redux HD): the last of a battle's seconds whose shots and aims the host's game doesn't hold the guest's
    /// to seeing: the guest sees the server's a mover update late, and its clock runs apart from the host's.
    /// </summary>
    constexpr float UnseenSeconds = 5.0f;
    /// <summary>Port-only (Redux HD): a streak weapon's bit in its master component's flags.</summary>
    constexpr uint8_t StreakFlag = 1;

    /// <summary>
    /// What a game sees a map's computer units do, frame by frame from the battle's start: the ones that went more than a
    /// tile from where they started, and the shots they fired (a weapon's recycle started, by the server's own fire or,
    /// in a guest's game, the server's fire it replays; a streak's only as far as its ammo went down, for a streak
    /// without a lock starts its recycle and fires nothing, 1998's FireWeapon); by roster index, so a match with more units than 1998's
    /// messages number (MCMatchFeature::ManyUnits) shows those past its 24 apart, and one with more than ManyUnits'
    /// (MCMatchFeature::MoreUnits) those past 64: each one's shots, and the turrets' aims at them.
    /// </summary>
    struct MCComputerWatch
    {
        bool Watching = false;
        std::map<int32_t, MCVector3D> Start;
        std::map<std::pair<int32_t, int32_t>, float> Ready;
        std::set<int32_t> Moved;
        std::set<int32_t> Fired;
        int32_t Shots = 0;
        /// <summary>Port-only (Redux HD): each unit's shots' match seconds, by roster index.</summary>
        std::map<int32_t, std::vector<float>> ShotTimes;
        /// <summary>Port-only (Redux HD): the mover each roster turret aims at (its roster index, or -1), and since when.</summary>
        std::map<int32_t, std::pair<int32_t, float>> Aiming;
        /// <summary>Port-only (Redux HD): every turret's aim seen (turret, mover; roster indexes).</summary>
        std::set<std::pair<int32_t, int32_t>> Aims;
        /// <summary>Port-only (Redux HD): the aims held <see cref="AimHeldSeconds"/>, by when each such hold began.</summary>
        std::map<std::pair<int32_t, int32_t>, float> HeldAims;
        /// <summary>Port-only (Redux HD): the match seconds of its last look (the battle's end, if the Renegades end it).</summary>
        float LastLook = 0.0f;
        /// <summary>Port-only (Redux HD): each unit's ammo of each type at the last look (part id, ammo index).</summary>
        std::map<std::pair<int32_t, int32_t>, int32_t> Ammo;

        /// <summary>How many of <paramref name="units"/> (roster indexes) are past 1998's 24.</summary>
        static size_t Past1998(const std::set<int32_t>& units)
        {
            return static_cast<size_t>(
                std::ranges::count_if(units, [](int32_t index) { return index >= MCMultiPlayer::MaxMovers1998; }));
        }

        /// <summary>Port-only (Redux HD): how many of <paramref name="units"/> (roster indexes) are past ManyUnits' 64.</summary>
        static size_t PastMany(const std::set<int32_t>& units)
        {
            return static_cast<size_t>(
                std::ranges::count_if(units, [](int32_t index) { return index >= MCMultiPlayer::MaxManyMovers; }));
        }

        void Begin()
        {
            Watching = true;

            for (const std::shared_ptr<MCMover>& unit : ComputerUnits())
            {
                Start[unit->PartId] = unit->GetPosition();
            }

            Look(false);
        }

        /// <summary>A shot of <paramref name="unit"/>'s seen.</summary>
        void Shot(MCMover& unit)
        {
            ++Shots;
            Fired.insert(unit.NetRosterIndex);
            ShotTimes[unit.NetRosterIndex].push_back(Scenario()->RunningTime);
            RenegadesWatch.GuardFired(unit);
        }

        void Look(bool count)
        {
            for (const std::shared_ptr<MCMover>& unit : ComputerUnits())
            {
                if ((unit->GetPosition() - Start[unit->PartId]).Magnitude() > MCTerrain::MetersPerVertex)
                {
                    Moved.insert(unit->NetRosterIndex);
                }

                // Port-only (Redux HD): by ammo type, the rounds spent since the last look that no other weapon's shot
                // took, and its streaks' recycles started: a streak's shot spends a round, a streak without a lock none.
                std::map<int32_t, int32_t> spent;
                std::map<int32_t, int32_t> streaks;

                for (int32_t weapon = unit->NumOther; weapon < unit->NumOther + unit->NumWeapons; ++weapon)
                {
                    const MCInventoryItem& item = unit->Inventory[static_cast<size_t>(weapon)];
                    const MCMasterComponent& fired = MasterComponentList[item.MasterID];
                    // Weapons without ammo (energy) never run out (MCMover::GetWeaponShots).
                    const bool rounds = fired.MissileType != 0;

                    if (rounds && !spent.contains(item.AmmoIndex))
                    {
                        const int32_t now = unit->GetAmmoTypeTotal(item.AmmoIndex);
                        int32_t& was = Ammo.try_emplace({unit->PartId, item.AmmoIndex}, now).first->second;
                        spent[item.AmmoIndex] = was - now;
                        was = now;
                    }

                    float& seen = Ready[{unit->PartId, weapon}];

                    if (count && item.ReadyTime != seen)
                    {
                        if (rounds && (fired.WeaponFlags & StreakFlag) != 0)
                        {
                            ++streaks[item.AmmoIndex];
                        }
                        else
                        {
                            Shot(*unit);

                            if (rounds)
                            {
                                --spent[item.AmmoIndex];
                            }
                        }
                    }

                    seen = item.ReadyTime;
                }

                for (const auto& [ammo, started] : streaks)
                {
                    for (int32_t shot = 0; shot < std::min(started, spent[ammo]); ++shot)
                    {
                        Shot(*unit);
                    }
                }
            }

            LookAtTurrets();
        }

        /// <summary>Port-only (Redux HD): what each roster turret aims at now.</summary>
        void LookAtTurrets()
        {
            const float now = Scenario()->RunningTime;
            LastLook = now;

            for (int32_t i = 0; i < MultiPlayer()->NumTurrets; ++i)
            {
                const std::shared_ptr<MCTurret> turret = MultiPlayer()->RosterTurret(i);
                const auto target =
                    turret != nullptr ? std::dynamic_pointer_cast<MCMover>(LockObject(turret->Target)) : nullptr;
                const int32_t aim = target != nullptr ? target->NetRosterIndex : -1;
                const auto [aiming, first] = Aiming.try_emplace(i, aim, now);

                if (!first && aiming->second.first != aim)
                {
                    aiming->second = {aim, now};
                }

                if (aim >= 0)
                {
                    Aims.insert({i, aim});

                    if (now - aiming->second.second >= AimHeldSeconds)
                    {
                        HeldAims.try_emplace({i, aim}, aiming->second.second);
                    }
                }
            }
        }

        /// <summary>
        /// Its counts; then each unit's shots (how many units, then each one's roster index and shots); then the aims seen
        /// (how many, then each turret's and mover's roster indexes).
        /// </summary>
        std::string Said() const
        {
            std::string said = std::format("{} {} {} {} {}\n{}", Moved.size(), Fired.size(), Shots, Past1998(Moved),
                                           Past1998(Fired), ShotTimes.size());

            for (const auto& [index, times] : ShotTimes)
            {
                said += std::format(" {} {}", index, times.size());
            }

            said += std::format("\n{}", Aims.size());

            for (const auto& [turret, mover] : Aims)
            {
                said += std::format(" {} {}", turret, mover);
            }

            return said + "\n";
        }
    };

    MCComputerWatch Watch;

    /// <summary>Where this game's player looks for the whole battle, when the test says.</summary>
    std::optional<MCVector3D> LooksAt;

    /// <summary>A frame paced by the clock (MCTwoGames::PacedFrame), the computer units and the third side watched.</summary>
    void PlayFrame()
    {
        if (LooksAt.has_value() && MultiPlayer() != nullptr && MultiPlayer()->InMission && Scenario() != nullptr &&
            Mission()->State != MCMissionState::Results)
        {
            ActiveMainCamera()->SetPosition(*LooksAt);
        }

        MCTwoGames::PacedFrame();

        if (Watch.Watching && MultiPlayer() != nullptr && MultiPlayer()->InMission && Scenario() != nullptr)
        {
            Watch.Look(true);
            RenegadesWatch.Look(true);
        }
    }

    /// <summary>Plays until <paramref name="done"/> (MCTwoGames::PlayUntil), watching as each frame goes.</summary>
    bool PlayUntil(const std::function<bool()>& done)
    {
        return MCTwoGames::PlayUntil(done, PlayFrame);
    }

    /// <summary>Plays until <paramref name="done"/> or ends the test (MCTwoGames::PlayTo), watching as each frame goes.</summary>
    void PlayTo(std::string_view what, const std::function<bool()>& done)
    {
        MCTwoGames::PlayTo(what, done, PlayFrame);
    }

    /// <summary>Whether the match is over in this game.</summary>
    bool Over()
    {
        return Mission()->State == MCMissionState::Results;
    }

    /// <summary>The map's buildings, gates, turrets and trees, by part.</summary>
    std::map<int32_t, std::shared_ptr<MCGameObject>> Buildings()
    {
        std::map<int32_t, std::shared_ptr<MCGameObject>> buildings;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                switch (object->ObjectClass)
                {
                    case MCObjectClass::Building:
                    case MCObjectClass::TreeBuilding:
                    case MCObjectClass::Gate:
                    case MCObjectClass::Turret:
                    case MCObjectClass::Tree:
                    case MCObjectClass::MiscTerrainObject:
                        buildings.emplace(object->PartId, std::static_pointer_cast<MCGameObject>(object));
                        break;
                    default:
                        break;
                }
            }
        }

        return buildings;
    }

    /// <summary>
    /// Makes the map's buildings burn and burst as an explosive tank does (1998's type 280), in each game: the default map
    /// has none of its own.
    /// </summary>
    void MakeExplosive()
    {
        constexpr uint32_t TankFire = 42;
        constexpr float TankBurnsEvery = 0.5f;
        constexpr float TankBurn = 5.0f;

        for (const auto& [part, object] : Buildings())
        {
            if (object->ObjectClass == MCObjectClass::TreeBuilding)
            {
                auto& type = static_cast<MCTreeBuildingType&>(*object->GetObjectType());
                type.BlownEffectId = TankFire;
                type.TimeToBurnDamage = TankBurnsEvery;
                type.BurnDamagePerTime = TankBurn;
            }
        }
    }

    /// <summary>
    /// The server sets every other such building alight, as a fire that spreads does: near its own player's view, near the
    /// guest's and near neither.
    /// </summary>
    /// <returns>The parts lit.</returns>
    std::vector<int32_t> LightBuildings()
    {
        constexpr int32_t BurnSeconds = 30;
        std::vector<int32_t> lit;
        bool next = true;

        for (const auto& [part, object] : Buildings())
        {
            if (object->ObjectClass != MCObjectClass::TreeBuilding || object->IsDestroyed() != 0)
            {
                continue;
            }

            if (next)
            {
                static_cast<MCTreeBuilding&>(*object).LightOnFire(BurnSeconds);
                MultiPlayer()->AddLightOnFireChunk(*object, BurnSeconds);
                lit.push_back(part);
            }

            next = !next;
        }

        return lit;
    }

    /// <summary>What stands, is hurt and is wrecked here, a line a building.</summary>
    std::string DescribeBuildings()
    {
        std::string said;

        for (const auto& [part, object] : Buildings())
        {
            said += std::format("{} class {} status {} damage {}\n", part, std::to_underlying(object->ObjectClass),
                                static_cast<int32_t>(object->Status), object->GetDamage());
        }

        return said;
    }

    /// <summary>Where a game has a unit of the match.</summary>
    struct MCUnit
    {
        int32_t PartId = 0;
        MCVector3D At;
    };

    /// <summary>The match's units (the roster both games keep in the same order) where this game has them.</summary>
    std::vector<MCUnit> Units()
    {
        std::vector<MCUnit> units;

        for (int32_t i = 0; i < MultiPlayer()->NumMovers; ++i)
        {
            if (const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(i); mover != nullptr)
            {
                units.push_back({.PartId = mover->PartId, .At = mover->GetPosition()});
            }
        }

        return units;
    }

    /// <summary>
    /// The match's movers that are this game's player's (<paramref name="mine"/>), or the other player's (not the map's
    /// computer units).
    /// </summary>
    std::vector<std::shared_ptr<MCMover>> Side(bool mine)
    {
        std::vector<std::shared_ptr<MCMover>> side;

        for (int32_t i = 0; i < MultiPlayer()->NumMovers; ++i)
        {
            if (const std::shared_ptr<MCMover> mover = MultiPlayer()->RosterMover(i);
                mover != nullptr && !IsComputerUnit(*mover) &&
                (mover->GetCommanderId() == MultiPlayer()->CheckInId) == mine)
            {
                side.push_back(mover);
            }
        }

        return side;
    }

    /// <summary>Port-only (Redux HD): this game's player's name, the owner line of its units.</summary>
    std::string_view PlayerName()
    {
        return HostEnded.empty() ? HostName : MCTest::Option(GuestNameOption).value_or(GuestName);
    }

    /// <summary>
    /// Port-only (Redux HD): the match map's third side as this game loaded it (SPEC-editor.md, "The third side"), against
    /// --match-third-side's (the map's own Renegades without it): its name and ally; its units under its commander, on its
    /// team (their own, or their ally's) and side, off the teams' rosters (a team's end is its players'), the cursor's
    /// owner line naming it (this player's units, the player); its turrets (the script's side 3) on its side. Where the
    /// map has none, nothing of it.
    /// </summary>
    void CheckThirdSideLoaded()
    {
        CHECK_EQ(MCOwnerLineName(*Side(true).front()), PlayerName());

        // Port fix (the user's 21 Dec): the owner line has a name's ™ in the game fonts' characters, as the hover tag
        // draws it, not its UTF-8 bytes (which showed as "â„¢").
        {
            const std::shared_ptr<MCFidpPlayer> me = MultiPlayer()->SessionManager->MyPlayer();
            REQUIRE(me != nullptr);
            const std::string name = me->Name;
            me->Name = std::format("{}{}", PlayerName(), TradeMarkUtf8);
            const std::string shown = MCOwnerLineName(*Side(true).front());
            me->Name = name;
            CHECK_EQ(shown, std::format("{}{}", PlayerName(), TradeMarkByte));
        }

        if (!MCMatchHas(MCMatchFeature::Renegades))
        {
            ThirdSideShown.reset();
            CHECK(RenegadesTeam() == nullptr);
            return;
        }

        const std::optional<MCThirdSideRun> run = ThirdSideRun();
        const MCThirdSide& side = Forces().ThirdSide;
        ThirdSideShown = side.Name;
        CHECK_EQ(side.Name, run.has_value() ? run->Name : MCRenegadesName);
        CHECK(side.Ally == (run.has_value() ? run->Ally : std::optional<int32_t>()));
        CHECK_EQ(RenegadesTeam() != nullptr, !side.Ally.has_value());
        const std::shared_ptr<MCTeam> team = ThirdSideTeam();
        REQUIRE(team != nullptr);
        size_t units = 0;

        for (const std::shared_ptr<MCMover>& unit : ComputerUnits())
        {
            if (unit->GetCommanderId() != MCForces::RenegadesCommander)
            {
                continue;
            }

            MCTest::Scope scope(std::format("the third side's unit {}", unit->PartId));
            ++units;
            CHECK(unit->GetTeam() == team);
            CHECK_EQ(unit->GetAlignment(), side.Alignment());
            CHECK(!std::ranges::contains(InnerSphereTeam()->GetRoster(), unit));
            CHECK(!std::ranges::contains(ClanTeam()->GetRoster(), unit));
            CHECK_EQ(MCOwnerLineName(*unit), side.Name);
        }

        size_t turrets = 0;
        size_t renegadeTurrets = 0;
        size_t sideTurrets = 0;

        for (int32_t i = 0; i < MultiPlayer()->NumTurrets; ++i)
        {
            if (const std::shared_ptr<MCTurret> turret = MultiPlayer()->RosterTurret(i); turret != nullptr)
            {
                ++turrets;
                renegadeTurrets += turret->GetAlignment() == MCRenegadesAlignment ? 1 : 0;
                sideTurrets += turret->GetAlignment() == side.Alignment() ? 1 : 0;
            }
        }

        std::cout << std::format(
            "  the third side \"{}\"{}: {} units on side {}; of {} turrets, {} on side 3 and {} on "
            "its side\n",
            side.Name, side.Ally.has_value() ? std::format(" alongside team {}", *side.Ally + 1) : "", units,
            side.Alignment(), turrets, renegadeTurrets, sideTurrets);
        CHECK(units > 0);
        // The script's side 3 is its side.
        CHECK(sideTurrets > 0);
        CHECK_EQ(renegadeTurrets > 0, !side.Ally.has_value());
    }

    /// <summary>Port-only (Redux HD): the third side's map's unit on patrol and where it stood at the start, as loaded.</summary>
    struct MCPatrolUnit
    {
        std::weak_ptr<MCMover> Unit;
        MCVector3D Start;
    };

    std::optional<MCPatrolUnit> Patrol;

    /// <summary>
    /// Port-only (Redux HD): the third side's map's unit on patrol (MCThirdSideMap) as this game loaded it, the map's
    /// orders carried by the match's start file in a brain parameter file of its own under the unit's pilot's number
    /// there: one computer unit's pilot has the patrol brain, and the orders in its brain's cells. Nothing without
    /// --match-third-side.
    /// </summary>
    void CheckPatrolLoaded()
    {
        Patrol.reset();

        if (!ThirdSideRun().has_value())
        {
            return;
        }

        std::vector<std::shared_ptr<MCMover>> patrols;

        for (const std::shared_ptr<MCMover>& unit : ComputerUnits())
        {
            if (const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
                pilot != nullptr && pilot->BrainStr == OrdersBrain)
            {
                patrols.push_back(unit);
            }
        }

        REQUIRE_EQ(patrols.size(), 1u);
        const std::shared_ptr<MCMover>& unit = patrols.front();
        const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
        CHECK_EQ(pilot->Memory[EngageRadiusCell].Real, PatrolEngageRadius);
        CHECK_EQ(pilot->Memory[RunCell].Integer, PatrolRun);
        CHECK_EQ(pilot->Memory[TacticCell].Integer, PatrolTactic);
        CHECK_EQ(pilot->Memory[MoveAndFireCell].Integer, PatrolMoveAndFire);
        Patrol = MCPatrolUnit{.Unit = unit, .Start = unit->GetPosition()};
        std::cout << std::format("  unit {} on patrol (pilot {}): its orders loaded, engage radius {:.0f}, run {}, "
                                 "move and fire {}\n",
                                 unit->PartId, pilot->Index, pilot->Memory[EngageRadiusCell].Real,
                                 pilot->Memory[RunCell].Integer, pilot->Memory[MoveAndFireCell].Integer);
    }

    /// <summary>Port-only (Redux HD): where the unit on patrol has got to since the start (<see cref="CheckPatrolLoaded"/>).</summary>
    void SayPatrol()
    {
        if (!Patrol.has_value())
        {
            return;
        }

        if (const std::shared_ptr<MCMover> unit = Patrol->Unit.lock(); unit != nullptr)
        {
            const MCVector3D went = unit->GetPosition() - Patrol->Start;
            std::cout << std::format(
                "  unit {} on patrol went {:.0f} ({:.0f} east, {:.0f} north) at the match's second "
                "{:.0f}\n",
                unit->PartId, went.Magnitude(), went.X, went.Y, Scenario()->RunningTime);
        }
    }

    /// <summary>Port-only (Redux HD): whether <paramref name="object"/> is the map's third side's: its unit, or on side 3.</summary>
    bool OnThirdSide(MCGameObject& object)
    {
        auto* unit = dynamic_cast<MCMover*>(&object);
        return object.GetAlignment() == MCRenegadesAlignment ||
               (unit != nullptr && unit->GetCommanderId() == MCForces::RenegadesCommander);
    }

    /// <summary>
    /// Port-only (Redux HD): the minimap as this game draws it now (MCMinimap::DrawObjects onto canvases of the map's
    /// pane, as the frame draws it on the MFD), <paramref name="when"/>. The dots, drawn without the sensor rings (a
    /// home sensor's ring may cross a contact's dot, as in 1998): the third side's units' in its ally colour where they
    /// fight alongside this player's team, and otherwise unseen, an unidentified contact's yellow or its enemy colour;
    /// nobody else's in either, nor the third side's in the other. Units within a few pixels of another side's dot are
    /// left out (the last drawn covers the rest). With the rings: alongside this player's team, the third side's rings
    /// in its colour too; as contacts, none in it while none is identified. On a map without a third side, nothing in
    /// either. With --shots, the window as the player sees it then, and both canvases.
    /// </summary>
    void CheckThirdSideDots(std::string_view when)
    {
        // An unidentified contact's yellow (MCMinimap::DrawObjects).
        constexpr uint8_t UnidentifiedColor = 10;
        // How near another dot (pixels, either way) a unit's may be covered.
        constexpr int32_t CoveredWithin = 3;
        // --shots keeps the window as the player sees it, its frame run first, so the canvases show what it shows.
        const std::optional<std::filesystem::path> shot = MCMenusPictures::ShotPath(std::format(
            "match {} minimap {} {}", PlayerName(), MCTest::Option(ThirdSideOption).value_or("renegades"), when));

        if (shot.has_value())
        {
            CHECK(MCTestGame::SaveWholeWindow(*shot));
        }

        MCTacticalMap& map = *TacticalMap();
        MCMinimap& minimap = map.Minimap();
        const MCPane kept = minimap.MapPane;
        const bool ranges = minimap.ShowRanges;
        // The minimap's objects as drawn: with or without the sensors' rings, and with or without the objectives'
        // markers, which the dots are drawn over (an unseen unit leaves its pixel to a marker under it).
        const auto drawnWith = [&minimap, &kept](bool rings, bool markers)
        {
            const std::shared_ptr<MCWindow> canvas = MCWindow::Make(kept.X1 + 1, kept.Y1 + 1);
            const bool shown = minimap.ShowRanges;
            const bool lit = MCMinimap::MarkersLit;
            minimap.ShowRanges = rings;
            MCMinimap::MarkersLit = lit && markers;
            minimap.MapPane = MCPane{canvas, kept.X0, kept.Y0, kept.X1, kept.Y1};
            minimap.DrawObjects();
            minimap.MapPane = kept;
            minimap.ShowRanges = shown;
            MCMinimap::MarkersLit = lit;
            return canvas;
        };

        const std::shared_ptr<MCWindow> drawn = drawnWith(ranges, true);
        const std::shared_ptr<MCWindow> dotsOnly = drawnWith(false, false);
        const auto colored = [](const MCWindow& canvas, uint8_t color)
        { return static_cast<size_t>(std::ranges::count(canvas.Bytes(), color)); };
        const auto pixelOf = [&map](MCGameObject& object)
        {
            MCVector3D at(object.GetPosition().X, object.GetPosition().Y, 0.0f);
            map.WorldToTacMap(at, true);
            return std::pair(static_cast<int32_t>(std::floor(at.X)), static_cast<int32_t>(std::floor(at.Y)));
        };

        const auto inPane = [&kept](std::pair<int32_t, int32_t> pixel)
        {
            return pixel.first >= kept.X0 && pixel.first <= kept.X1 && pixel.second >= kept.Y0 &&
                   pixel.second <= kept.Y1;
        };

        const auto dotAt = [&dotsOnly](std::pair<int32_t, int32_t> pixel)
        {
            return dotsOnly->Bytes()[static_cast<size_t>(pixel.second) * static_cast<size_t>(dotsOnly->XMax + 1) +
                                     static_cast<size_t>(pixel.first)];
        };

        if (!ThirdSideShown.has_value())
        {
            CHECK_EQ(colored(*drawn, MCTacticalMap::ThirdSideAllyColor), 0u);
            CHECK_EQ(colored(*drawn, MCTacticalMap::ThirdSideEnemyColor), 0u);
            return;
        }

        // Every dot that may be drawn: the units standing, in play, and the turrets this player's team has in sight.
        std::vector<std::shared_ptr<MCBigGameObject>> contacts = HomeTeam()->GetSensorContacts();
        std::ranges::copy(HomeTeam()->GetLosContacts(), std::back_inserter(contacts));
        std::vector<std::pair<std::shared_ptr<MCGameObject>, std::pair<int32_t, int32_t>>> dots;
        std::vector<std::shared_ptr<MCMover>> units = Side(true);
        std::ranges::copy(Side(false), std::back_inserter(units));
        std::ranges::copy(ComputerUnits(), std::back_inserter(units));

        for (const std::shared_ptr<MCMover>& unit : units)
        {
            if (unit->IsDisabled() == 0 && unit->GetExists() != 0 && unit->GetAwake() != 0)
            {
                dots.emplace_back(unit, pixelOf(*unit));
            }
        }

        for (const std::shared_ptr<MCBigGameObject>& contact : contacts)
        {
            if (const auto turret = std::dynamic_pointer_cast<MCTurret>(contact); turret != nullptr)
            {
                dots.emplace_back(turret, pixelOf(*turret));
            }
        }

        const bool alongside = ThirdSideTeam() == HomeTeam();
        // Cyan where it fights alongside this player's team, orange where it fights it; never the other.
        const uint8_t expected = alongside ? MCTacticalMap::ThirdSideAllyColor : MCTacticalMap::ThirdSideEnemyColor;
        const uint8_t other = alongside ? MCTacticalMap::ThirdSideEnemyColor : MCTacticalMap::ThirdSideAllyColor;
        size_t thirdSide = 0;
        size_t seen = 0;

        for (const auto& [object, pixel] : dots)
        {
            const auto unit = std::dynamic_pointer_cast<MCMover>(object);

            if (unit == nullptr || !inPane(pixel) ||
                std::ranges::any_of(dots,
                                    [&object, &pixel](const auto& other)
                                    {
                                        return OnThirdSide(*other.first) != OnThirdSide(*object) &&
                                               std::abs(other.second.first - pixel.first) <= CoveredWithin &&
                                               std::abs(other.second.second - pixel.second) <= CoveredWithin;
                                    }))
            {
                continue;
            }

            const uint8_t color = dotAt(pixel);
            MCTest::Scope scope(std::format("{}: unit {}'s dot at {},{}, colour {:#04x}", when, unit->PartId,
                                            pixel.first, pixel.second, color));

            if (!OnThirdSide(*unit))
            {
                CHECK((color != MCTacticalMap::ThirdSideAllyColor && color != MCTacticalMap::ThirdSideEnemyColor));
                continue;
            }

            ++thirdSide;
            seen += color == expected ? 1 : 0;

            if (alongside)
            {
                CHECK_EQ(color, expected);
            }
            else
            {
                CHECK((color == 0 || color == UnidentifiedColor || color == expected));
            }
        }

        std::cout << std::format(
            "  {}'s minimap {}: {} of the third side's {} dots apart in its colour ({}); {} pixels "
            "in it, {} with the rings\n",
            PlayerName(), when, seen, thirdSide, alongside ? "alongside" : "as contacts", colored(*dotsOnly, expected),
            colored(*drawn, expected));
        CHECK_EQ(colored(*drawn, other), 0u);

        if (alongside)
        {
            CHECK(thirdSide > 0);
            CHECK(!ranges || colored(*drawn, expected) > colored(*dotsOnly, expected));
        }
        else if (colored(*dotsOnly, expected) == 0)
        {
            // None identified: their rings say nothing of whose they are either.
            CHECK_EQ(colored(*drawn, expected), 0u);
        }

        // --shots: both canvases (their palette indices, a byte a pixel at the window's own coordinates), which tell a
        // dot from a ring for a picture of the colours before the third side had its own.
        if (shot.has_value())
        {
            for (const auto& [canvas, kind] : {std::pair(drawn, "drawn"), std::pair(dotsOnly, "dots")})
            {
                std::filesystem::path bytes = *shot;
                bytes.replace_extension(std::format("{} {}x{}.bin", kind, canvas->XMax + 1, canvas->YMax + 1));
                std::ofstream(bytes, std::ios::binary)
                    .write(reinterpret_cast<const char*>(canvas->Bytes().data()),
                           static_cast<std::streamsize>(canvas->Bytes().size()));
            }
        }
    }

    /// <summary>
    /// From the room's BEGIN PLANNING to the battle, as each player goes: the 'Mechs and MechWarriors bought, the drop
    /// filled, BEGIN MISSION, the load, and the match started by the host once both are in.
    /// </summary>
    void IntoTheBattle()
    {
        PlayTo("the match's briefing", [] { return MCCampaignMenu::Shown(); });
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);

        // A map may bring each side's force, already in the drop.
        if (!MCDeploy::CanBegin())
        {
            MCRemadeTest::FieldMechs(screen, MechsFielded());
        }

        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        PlayFrame();

        // --shots keeps the briefing each game shows before the drop.
        if (MCTest::Option("shots").has_value())
        {
            static_cast<void>(MCMenusPictures::MenusDrawnAt(
                ShotWindow, std::format("match {} briefing", HostEnded.empty() ? HostName : GuestName)));
        }

        for (const std::shared_ptr<MCLogPart>& unit : MCDeploy::ReadyUnits())
        {
            CHECK(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
            CHECK(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
        }

        PlayFrame();
        REQUIRE(MCDeploy::CanBegin());
        screen.PressBegin();
        PlayTo("the battle",
               [] { return MultiPlayer()->InMission && Scenario() != nullptr && !Scenario()->StartingUp && Turn > 1; });
        CHECK(MCTestGuest::DialogText().empty());
        // Port-only (Redux HD): a map's third side, where it has one.
        CheckThirdSideLoaded();
        CheckPatrolLoaded();
        // Port-only (Redux HD): BETTER PATHFINDING as the host's game has it, in the guest's too.
        CHECK_EQ(MCGroupMoves::InForce(), HostsBetterPathfinding);
        CheckThirdSideDots("at the start");
    }

    /// <summary><paramref name="order"/> given to <paramref name="units"/>, as a click or a key in the battle gives it.</summary>
    void Order(std::span<const std::shared_ptr<MCMover>> units, const MCTacticalOrder& order)
    {
        MCCommandParser& parser = *TacticalInterface()->CommandParser;
        parser.ClearSubjects();

        for (const std::shared_ptr<MCMover>& mover : units)
        {
            REQUIRE(parser.AddSubject(mover->PartId));
        }

        REQUIRE(parser.SendTacOrder(order, false));
    }

    /// <summary><paramref name="order"/> given to this player's units.</summary>
    void OrderMine(const MCTacticalOrder& order)
    {
        Order(Side(true), order);
    }

    /// <summary>A click's order to go to <paramref name="at"/>.</summary>
    MCTacticalOrder GoTo(const MCVector3D& at)
    {
        const MCWayPathPoint point{at, true};
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        return order;
    }

    /// <summary>The order to stop.</summary>
    MCTacticalOrder Stop()
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Stop, 0);
        return order;
    }

    /// <summary>Plays until <paramref name="seconds"/> of the match are over, or the match is.</summary>
    void PlayToSecond(float seconds)
    {
        PlayTo(std::format("the match's second {}", seconds),
               [seconds] { return Over() || Scenario()->RunningTime >= seconds; });
    }

    /// <summary>The map's computer unit against <paramref name="unit"/>'s team nearest it, standing; null for none.</summary>
    std::shared_ptr<MCMover> NearestComputerEnemy(MCMover& unit)
    {
        const MCVector3D from = unit.GetPosition();
        std::shared_ptr<MCMover> nearest;

        for (const std::shared_ptr<MCMover>& other : ComputerUnits())
        {
            if (other->GetTeam() != unit.GetTeam() && other->IsDisabled() == 0 &&
                (nearest == nullptr ||
                 (other->GetPosition() - from).Magnitude() < (nearest->GetPosition() - from).Magnitude()))
            {
                nearest = other;
            }
        }

        return nearest;
    }

    /// <summary>
    /// The unit this game's player attacks: the nearest of the map's computer units against it, where the map has some
    /// (they fight back), or else the other player's first.
    /// </summary>
    std::shared_ptr<MCMover> Enemy()
    {
        const std::shared_ptr<MCMover> nearest = NearestComputerEnemy(*Side(true).front());
        return nearest != nullptr ? nearest : Side(false).front();
    }

    /// <summary>Port-only (Redux HD): how many of the map's third side's guards stand (not disabled), whoever's side.</summary>
    int32_t RenegadesStanding()
    {
        return static_cast<int32_t>(std::ranges::count_if(
            ComputerUnits(), [](const std::shared_ptr<MCMover>& unit)
            { return unit->GetCommanderId() == MCForces::RenegadesCommander && unit->IsDisabled() == 0; }));
    }

    /// <summary>
    /// Port-only (Redux HD): the Renegades' captureable buildings (a script puts them on the Renegades' side,
    /// captureable): the one nearest <paramref name="near"/>, and how many there are.
    /// </summary>
    std::pair<std::shared_ptr<MCGameObject>, size_t> NearestRenegadesCaptureable(const MCVector3D& near)
    {
        std::set<int32_t> parts;
        static_cast<void>(ObjectList()->FindIf(
            [&parts](MCBaseObject& object)
            {
                auto* building = dynamic_cast<MCGameObject*>(&object);

                if (building != nullptr &&
                    (building->ObjectClass == MCObjectClass::Building ||
                     building->ObjectClass == MCObjectClass::TreeBuilding) &&
                    building->GetAlignment() == MCRenegadesAlignment && building->IsCaptureable() != 0)
                {
                    parts.insert(building->PartId);
                }

                return false;
            }));
        REQUIRE(!parts.empty());
        std::shared_ptr<MCGameObject> nearest;

        for (const int32_t part : parts)
        {
            const auto control = std::dynamic_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(part));

            if (control != nullptr && (nearest == nullptr || (control->GetPosition() - near).Magnitude() <
                                                                 (nearest->GetPosition() - near).Magnitude()))
            {
                nearest = control;
            }
        }

        return {nearest, parts.size()};
    }

    /// <summary>
    /// Port-only (Redux HD): the server captures for this game's player the Renegades' turret control nearest
    /// <paramref name="near"/> (<paramref name="what"/>), as a capture order ends (MCTacticalOrder: the building captured,
    /// on the capturer's side and commander). The map's script then turns that control's turrets to the side, in every
    /// game.
    /// </summary>
    void CaptureControlNear(const MCVector3D& near, std::string_view what)
    {
        const auto [nearest, count] = NearestRenegadesCaptureable(near);
        REQUIRE(nearest != nullptr);
        const std::shared_ptr<MCMover> mine = Side(true).front();
        nearest->SetCaptured();
        nearest->SetAlignment(mine->GetAlignment());
        nearest->SetCommanderId(mine->GetCommanderId());
        std::cout << std::format("  captured the Renegades' turret control {} (of {}) for side {}, {:.0f} from {}\n",
                                 nearest->PartId, count, mine->GetAlignment(),
                                 (nearest->GetPosition() - near).Magnitude(), what);
    }

    /// <summary>
    /// Port-only (Redux HD): the Renegades' standing turret nearest <paramref name="unit"/>, where a side walking at their
    /// base first comes under fire; null for none.
    /// </summary>
    std::shared_ptr<MCTurret> NearestRenegadesTurret(MCMover& unit)
    {
        const MCVector3D from = unit.GetPosition();
        std::shared_ptr<MCTurret> nearest;

        for (int32_t i = 0; i < MultiPlayer()->NumTurrets; ++i)
        {
            const std::shared_ptr<MCTurret> turret = MultiPlayer()->RosterTurret(i);

            if (turret != nullptr && !turret->Destroyed && turret->GetAlignment() == MCRenegadesAlignment &&
                (nearest == nullptr ||
                 (turret->GetPosition() - from).Magnitude() < (nearest->GetPosition() - from).Magnitude()))
            {
                nearest = turret;
            }
        }

        return nearest;
    }

    /// <summary>
    /// Port-only (Redux HD): the Renegades' turret with one of their guards deepest in its reach (its type's attack
    /// radius), and that guard; nulls for none.
    /// </summary>
    std::pair<std::shared_ptr<MCTurret>, std::shared_ptr<MCMover>> TurretOverGuard()
    {
        std::pair<std::shared_ptr<MCTurret>, std::shared_ptr<MCMover>> deepest;
        // A guard's distance as a share of the turret's reach: under 1, in it.
        float deepestShare = 1.0f;

        for (int32_t i = 0; i < MultiPlayer()->NumTurrets; ++i)
        {
            const std::shared_ptr<MCTurret> turret = MultiPlayer()->RosterTurret(i);

            if (turret == nullptr || turret->Destroyed || turret->GetAlignment() != MCRenegadesAlignment)
            {
                continue;
            }

            const float reach = turret->TypeAs<MCTurretType>().AttackRadius;

            for (const std::shared_ptr<MCMover>& guard : ComputerUnits())
            {
                if (reach <= 0.0f || guard->GetTeam() != RenegadesTeam() || guard->IsDisabled() != 0)
                {
                    continue;
                }

                const float share =
                    static_cast<float>((guard->GetPosition() - turret->GetPosition()).Magnitude()) / reach;

                if (share < deepestShare)
                {
                    deepestShare = share;
                    deepest = {turret, guard};
                }
            }
        }

        return deepest;
    }

    /// <summary>
    /// Port-only (Redux HD): the server captures two of the Renegades' turret controls for this game's player, as a player
    /// takes a control to turn its turrets on an enemy: the one nearest the other player's units, and the one nearest the
    /// turret with a guard deepest in its reach (a map's control has the turrets nearest it).
    /// </summary>
    void CaptureControls()
    {
        CaptureControlNear(Side(false).front()->GetPosition(), "the other player's first unit");
        const auto [turret, guard] = TurretOverGuard();
        REQUIRE(turret != nullptr);
        CaptureControlNear(turret->GetPosition(),
                           std::format("turret {}, {:.0f} from guard {}", turret->PartId,
                                       (guard->GetPosition() - turret->GetPosition()).Magnitude(), guard->PartId));
    }

    /// <summary>
    /// A minute's battle as a player fights it: the units sent at the other side (on a map with the Renegades, at the
    /// nearest of their turrets), then at its first unit (or the map's nearest computer unit against them), then stopped
    /// and given the time to stand still. Where this game has the match's units at its end.
    /// </summary>
    std::vector<MCUnit> Battle()
    {
        const std::vector<MCUnit> start = Units();
        REQUIRE(!Side(true).empty());
        REQUIRE_EQ(Side(false).size(), Side(true).size());
        REQUIRE_EQ(start.size(), Side(true).size() * Players + ComputerUnits().size());
        std::cout << std::format("  {} units, {} of them the map's computer units\n", start.size(),
                                 ComputerUnits().size());
        Watch.Begin();
        RenegadesWatch.Begin();
        // Port-only (Redux HD): their base walked at and its controls captured only where the third side is both teams'
        // enemy: alongside a team its turrets and controls are that team's.
        RenegadesMatch = RenegadesTeam() != nullptr;

        if (!MCTest::Option(MapOption).has_value())
        {
            REQUIRE_EQ(Side(true).size(), MechsFielded());
            // Each player looks at another end of the map, for the whole battle.
            const std::map<int32_t, std::shared_ptr<MCGameObject>> buildings = Buildings();
            REQUIRE(!buildings.empty());
            MakeExplosive();
            LooksAt =
                (MultiPlayer()->IsServer != 0 ? buildings.begin() : std::prev(buildings.end()))->second->GetPosition();
        }

        const std::shared_ptr<MCMover> enemy = Enemy();
        // Port-only (Redux HD): on a map with the Renegades, each side walks first at their base, whose turrets stand
        // between its landing zone and the guards (the Starbase lands both teams out of the turrets' reach).
        const std::shared_ptr<MCTurret> base = RenegadesMatch ? NearestRenegadesTurret(*Side(true).front()) : nullptr;
        OrderMine(GoTo(base != nullptr ? base->GetPosition() : enemy->GetPosition()));
        PlayToSecond(AdvanceSeconds);

        if (!Over())
        {
            CheckThirdSideDots("in the battle");
        }

        std::vector<int32_t> lit;

        if (!Over() && LooksAt.has_value() && MultiPlayer()->IsServer != 0)
        {
            lit = LightBuildings();
        }

        if (!Over())
        {
            MCTacticalOrder attack;
            attack.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
            // Port-only (Redux HD): the Renegades' guards walk their patrols: the nearest as the attack goes in.
            attack.Target = RenegadesMatch ? Enemy() : enemy;
            attack.AttackParams.Type = 1;
            attack.AttackParams.Range = OptimalRange;
            OrderMine(attack);

            // Port-only (Redux HD): on a map with the Renegades, the server captures turret controls as the attack goes
            // in, for the battle's rest.
            if (RenegadesMatch && MultiPlayer()->IsServer)
            {
                CaptureControls();
            }

            PlayToSecond(BattleSeconds);
        }

        if (!Over())
        {
            OrderMine(Stop());
            PlayToSecond(BattleSeconds + StandingSeconds);
        }

        if (RenegadesWatch.Watching)
        {
            std::cout << std::format("  the third side's guards: {} of {} moved, {} fired {} shots; shots seen: {}\n",
                                     Watch.Moved.size(), Watch.Start.size(), Watch.Fired.size(), Watch.Shots,
                                     RenegadesWatch.Described());
        }

        SayPatrol();

        if (!Over())
        {
            CheckThirdSideDots("after the battle");
        }

        if (Over())
        {
            std::cout << std::format("  the match ended in battle at its second {:.0f}, result {}\n",
                                     Scenario()->RunningTime, ScenarioResult);
            return {};
        }

        if (!lit.empty())
        {
            const std::map<int32_t, std::shared_ptr<MCGameObject>> buildings = Buildings();
            const auto burnt =
                std::ranges::count_if(lit, [&buildings](int32_t part)
                                      { return !buildings.contains(part) || buildings.at(part)->IsDestroyed() != 0; });
            std::cout << std::format("  {} buildings lit, {} burnt down\n", lit.size(), burnt);
            CHECK_EQ(static_cast<size_t>(burnt), lit.size());
        }

        const std::vector<MCUnit> end = Units();
        REQUIRE_EQ(end.size(), start.size());

        for (size_t i = 0; i < end.size(); ++i)
        {
            const double went = (end[i].At - start[i].At).Magnitude();
            std::cout << std::format("  unit {} went {:.0f}\n", end[i].PartId, went);

            // Another map's units may have only a jump out of where they drop.
            if (!MCTest::Option(MapOption).has_value())
            {
                CHECK(went > MCTerrain::MetersPerVertex);
            }
        }

        if (!Watch.Start.empty())
        {
            std::cout << std::format(
                "  the map's computer units: {} of {} moved, {} fired {} shots; past 1998's 24, {} "
                "moved and {} fired\n",
                Watch.Moved.size(), Watch.Start.size(), Watch.Fired.size(), Watch.Shots,
                MCComputerWatch::Past1998(Watch.Moved), MCComputerWatch::Past1998(Watch.Fired));
        }

        return end;
    }

    /// <summary>
    /// The battle's chat (<see cref="HostChat"/>, then <see cref="GuestChat"/> once the host's have come), each line typed
    /// as a player does: Enter opens the chat line, the text, Enter sends it. Both games' windows then hold the same last
    /// lines, in order (<see cref="RecordedChat"/>).
    /// </summary>
    /// <summary>
    /// Port fix: this game's latency line (Ctrl+Alt+P twice: the host's latencies to each player, a guest's to the host)
    /// is drawn in the interface's cyan, where 1998's showed Windows' own (the port's entry was black, or a movie's).
    /// </summary>
    void CheckLatencyLine()
    {
        // The line's place on the screen (MCViewWindow), past the interface's column; its letters' rows.
        constexpr int32_t LineLeft = 180;
        constexpr int32_t LineTop = 72;
        constexpr int32_t LineRows = 16;
        constexpr int32_t ShowStats = 2;
        constexpr int32_t SettleFrames = 3;
        // The interface's cyan (#00b4e0 in both battle palettes), written here rather than read from the game, so a
        // line drawn in another entry fails.
        constexpr uint8_t InterfaceCyan = 0xe4;

        const auto cyanPixels = []
        {
            for (int32_t frame = 0; frame < SettleFrames; frame++)
            {
                MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
            }

            const std::vector<uint8_t> screen = MCScreenInput::ShownScreen();
            const int32_t across = ScreenWindow()->Width();
            int32_t count = 0;

            for (int32_t y = LineTop; y < LineTop + LineRows; y++)
            {
                for (int32_t x = LineLeft; x < across; x++)
                {
                    count += screen.at(static_cast<size_t>(y * across + x)) == InterfaceCyan ? 1 : 0;
                }
            }

            return count;
        };

        // Port fix (the user's 21 Dec): the line names the other player with their name's ™ in the font's characters,
        // not its UTF-8 bytes (which showed as "â„¢").
        MCSessionManager& session = *MultiPlayer()->SessionManager;
        const std::shared_ptr<MCFidpPlayer> me = session.MyPlayer();
        const auto other = std::ranges::find_if(session.Players, [&me](const auto& player) { return player != me; });
        REQUIRE(other != session.Players.end());
        const std::string name = (*other)->Name;
        (*other)->Name = std::format("{}{}", name, TradeMarkUtf8);
        const std::optional<std::string> stats = session.GetStats();
        (*other)->Name = name;
        REQUIRE(stats.has_value());
        CHECK(stats->find(std::format("{}{}", name, TradeMarkByte)) != std::string::npos);
        CHECK(stats->find(TradeMarkUtf8) == std::string::npos);

        const int32_t without = cyanPixels();
        DisplayProfileData = ShowStats;
        const int32_t with = cyanPixels();
        DisplayProfileData = 0;
        CHECK(with > without);
    }

    void ChatLeg(const std::filesystem::path& folder)
    {
        const std::filesystem::path guestInBattle = folder / GuestInBattleSignal;
        auto shows = [](std::string_view text)
        {
            const std::vector<MCGuiChatWindow::ChatLine>& lines = TacticalMap()->ChatWindow->ShownLines();
            return !lines.empty() && lines.back().Text.ends_with(text);
        };

        auto type = [&shows](std::span<const std::string_view> said)
        {
            for (const std::string_view line : said)
            {
                MCScreenInput::RealKey(SDL_SCANCODE_RETURN);

                for (const char letter : line)
                {
                    MCScreenInput::SendKey(static_cast<uint8_t>(letter));
                }

                MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
                CHECK(shows(line));
            }
        };

        if (MultiPlayer()->IsServer != 0)
        {
            PlayTo("the guest in the battle", [&guestInBattle] { return std::filesystem::exists(guestInBattle); });
            type(HostChat);
            PlayTo("the guest's chat", [&shows] { return shows(GuestChat.back()); });
        }
        else
        {
            Say(guestInBattle, "1");
            PlayTo("the host's chat", [&shows] { return shows(HostChat.back()); });
            type(GuestChat);
        }

        std::vector<std::string> lines;

        for (const MCGuiChatWindow::ChatLine& line : TacticalMap()->ChatWindow->ShownLines())
        {
            lines.push_back(line.Text);
        }

        const uint64_t digest = MCTestGuest::LinesDigest(lines);
        std::cout << std::format("  {}'s chat window: {} lines of the {} sent, {:#018x}\n", PlayerName(), lines.size(),
                                 HostChat.size() + GuestChat.size(), digest);
        CHECK(lines.size() < HostChat.size() + GuestChat.size());
        CHECK_EQ(digest, RecordedChat);

        // Port-only (Redux HD): the game keeps the whole match's chat, the window the last lines that fit.
        std::vector<std::string> chat;

        for (const MCLogChat::HistoryLine& line : MultiPlayer()->Chat.Lines)
        {
            chat.push_back(line.Text);
        }

        std::vector<std::string_view> said(HostChat.begin(), HostChat.end());
        said.insert(said.end(), GuestChat.begin(), GuestChat.end());
        REQUIRE(chat.size() >= said.size());
        CHECK(std::ranges::equal(std::span(chat).last(lines.size()), lines));
        CHECK(std::ranges::equal(std::span(chat).last(said.size()), said,
                                 [](const std::string& line, std::string_view text) { return line.ends_with(text); }));
    }

    /// <summary>The players <paramref name="results"/> lists, by kills, a line each.</summary>
    std::string PlacesOf(const MCResultsScreen& results)
    {
        std::string places;

        for (const MCResultsScreen::MCPlaceRow& place : results.Places())
        {
            places += std::format("{} {} {} {}\n", place.At, place.Name, place.Kills, place.Side);
        }

        std::cout << std::format("  the results:\n{}", places);
        return places;
    }

    /// <summary>
    /// The match's results, then DONE: back at the LAN games, nothing said over them. The results' players by kills.
    /// </summary>
    std::string Leave()
    {
        PlayTo("the results", [] { return Over() && Mission()->ResultsUp(); });
        const auto results = MCRemadeTest::OnTop<MCResultsScreen>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(results != nullptr);
        // Port-only (Redux HD): and the third side's line under its name, where the map has one.
        CHECK_EQ(results->Places().size(), Players + (ThirdSideShown.has_value() ? 1 : 0));
        CHECK_EQ(std::ranges::count_if(results->Places(), [](const MCResultsScreen::MCPlaceRow& place)
                                       { return ThirdSideShown.has_value() && place.Name == *ThirdSideShown; }),
                 ThirdSideShown.has_value() ? 1 : 0);
        const std::string places = PlacesOf(*results);

        // Each side's pilots in the twelve boxes, a side at a time: this game's player's first, C the enemy's, round.
        REQUIRE_EQ(results->Pages().size(), 2u);
        CHECK_EQ(results->PageShown(), 0u);

        for (const size_t page : {1u, 0u})
        {
            CHECK(!results->Pilots().empty());
            CHECK(std::ranges::all_of(results->Pilots(), [](const MCResultsScreen::MCPilotCard& card)
                                      { return card.Shown && !card.Name.empty() && !card.Promoted; }));
            MCScreenInput::RealKey(SDL_SCANCODE_C);
            MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
            CHECK_EQ(results->PageShown(), page);
        }

        results->MoveOn();
        PlayTo("the LAN games", [] { return MCTestGuest::OnLan(); });
        CHECK(Scenario() == nullptr);
        CHECK(MCTestGuest::DialogText().empty());
        return places;
    }

    /// <summary>Says where this game has <paramref name="units"/> in <paramref name="file"/>, for <see cref="CompareUnits"/>.</summary>
    void SayUnits(const std::filesystem::path& file, const std::vector<MCUnit>& units)
    {
        std::string said;

        for (const MCUnit& unit : units)
        {
            said += std::format("{} {} {}\n", unit.PartId, unit.At.X, unit.At.Y);
        }

        Say(file, said);
    }

    /// <summary>
    /// Where this game had the units at the battle's end (<paramref name="units"/>) against where the guest's had them
    /// then: the players' within a tile, standing still; the map's computer units, which may be on the move, within
    /// <see cref="MovingApartTiles"/>.
    /// </summary>
    void CompareUnits(const std::filesystem::path& file, const std::vector<MCUnit>& units)
    {
        std::istringstream theirs(Heard(file));

        for (const MCUnit& unit : units)
        {
            MCUnit seen;
            REQUIRE(theirs >> seen.PartId >> seen.At.X >> seen.At.Y);
            CHECK_EQ(seen.PartId, unit.PartId);
            const auto mover = std::dynamic_pointer_cast<MCMover>(ObjectList()->FindObjectFromPart(unit.PartId));
            const bool computer = mover != nullptr && IsComputerUnit(*mover);
            const float apart = std::hypot(unit.At.X - seen.At.X, unit.At.Y - seen.At.Y);
            std::cout << std::format("  {} {} stands {:.0f} apart in the two games\n",
                                     computer ? "computer unit" : "unit", unit.PartId, apart);
            CHECK(apart < MCTerrain::MetersPerVertex * (computer ? MovingApartTiles : 1.0f));
        }
    }

    /// <summary>
    /// That the two games agree on every building, gate, turret and tree, their cameras apart: the same ones stand, are
    /// hurt as much and are wrecked.
    /// </summary>
    void CompareBuildings(const std::filesystem::path& file)
    {
        std::istringstream theirs(Heard(file));
        std::istringstream ours(DescribeBuildings());
        std::string seen;
        std::string here;
        int32_t buildings = 0;

        while (std::getline(ours, here))
        {
            buildings++;
            std::getline(theirs, seen);

            if (seen != here)
            {
                std::cout << std::format("  a building apart: {} here, {} at the guest's\n", here, seen);
            }

            CHECK(seen == here);
        }

        CHECK(!std::getline(theirs, seen));
        std::cout << std::format("  {} buildings, gates, turrets and trees compared\n", buildings);
    }

    /// <summary>
    /// That both games saw the map's computer units move and fight (this one's <see cref="Watch"/>, the guest's in
    /// <paramref name="file"/>): some went more than a tile, and some fired.
    /// </summary>
    void CompareComputerUnits(const std::filesystem::path& file)
    {
        size_t moved = 0;
        size_t fired = 0;
        int32_t shots = 0;
        size_t movedPast = 0;
        size_t firedPast = 0;
        std::istringstream theirs(Heard(file));
        REQUIRE(theirs >> moved >> fired >> shots >> movedPast >> firedPast);
        std::cout << std::format(
            "  the guest's game saw {} of them move, {} fire {} shots; past 1998's 24, {} move and "
            "{} fire\n",
            moved, fired, shots, movedPast, firedPast);
        CHECK(!Watch.Moved.empty());
        CHECK(!Watch.Fired.empty());
        CHECK(moved > 0);
        CHECK(fired > 0);

        // More units than 1998's messages number: both games saw those past its 24 move and, but on a third side
        // alongside a team, fire. Alongside a team (--match-third-side team1, team2) the third side fights only the
        // other team, whose units its farther ones don't meet before the battle ends: 2 of them moved and none fired in
        // every such run since more-units met third-side; the enemy and 256-unit runs see them fire.
        if (MultiPlayer()->NumMovers > MCMultiPlayer::MaxMovers1998)
        {
            CHECK(MCComputerWatch::Past1998(Watch.Moved) > 0);
            CHECK(movedPast > 0);

            if (const std::optional<MCThirdSideRun> run = ThirdSideRun(); !run.has_value() || !run->Ally.has_value())
            {
                CHECK(MCComputerWatch::Past1998(Watch.Fired) > 0);
                CHECK(firedPast > 0);
            }
        }

        std::map<int32_t, size_t> shotsSeen;
        size_t units = 0;
        REQUIRE(theirs >> units);

        for (size_t i = 0; i < units; ++i)
        {
            int32_t index = 0;
            REQUIRE(theirs >> index);
            REQUIRE(theirs >> shotsSeen[index]);
        }

        std::set<std::pair<int32_t, int32_t>> aimsSeen;
        size_t aims = 0;
        REQUIRE(theirs >> aims);

        for (size_t i = 0; i < aims; ++i)
        {
            std::pair<int32_t, int32_t> aim;
            REQUIRE(theirs >> aim.first >> aim.second);
            aimsSeen.insert(aim);
        }

        // Port-only (Redux HD): more units than ManyUnits' messages number (MCMatchFeature::MoreUnits): both games saw
        // those past its 64 move and fire; the guest saw every shot of theirs the host's did, and every turret's aim at
        // one of them the host's held, but in the battle's last seconds.
        if (MultiPlayer()->NumMovers > MCMultiPlayer::MaxManyMovers)
        {
            CHECK(MCComputerWatch::PastMany(Watch.Moved) > 0);
            CHECK(MCComputerWatch::PastMany(Watch.Fired) > 0);
            // What the host's game saw by the battle's end (its minute and the guards' standing, or when the Renegades
            // ended it), but its last seconds, which may not have reached the guest's game.
            const float seenBy = std::min(BattleSeconds + StandingSeconds, Watch.LastLook) - UnseenSeconds;
            size_t firing = 0;
            size_t hostShots = 0;
            size_t guestShots = 0;
            // The units under 64, whose shots ManyUnits' messages carry, for the watch's own misses beside them.
            size_t hostShotsUnder = 0;
            size_t guestShotsUnder = 0;

            for (const auto& [index, times] : Watch.ShotTimes)
            {
                const auto shots =
                    static_cast<size_t>(std::ranges::count_if(times, [seenBy](float at) { return at < seenBy; }));

                if (index < MCMultiPlayer::MaxManyMovers)
                {
                    hostShotsUnder += shots;
                    guestShotsUnder += std::min(shots, shotsSeen[index]);
                    continue;
                }

                if (shots == 0)
                {
                    continue;
                }

                MCTest::Scope scope(std::format("unit {}: {} shots", index, shots));
                ++firing;
                hostShots += shots;
                guestShots += std::min(shots, shotsSeen[index]);
                CHECK(shotsSeen[index] >= shots);
            }

            size_t held = 0;

            for (const auto& [aim, since] : Watch.HeldAims)
            {
                if (aim.second >= MCMultiPlayer::MaxManyMovers && since + AimHeldSeconds < seenBy)
                {
                    MCTest::Scope scope(std::format("turret {} at unit {} from {:.1f}", aim.first, aim.second, since));
                    ++held;
                    CHECK(aimsSeen.contains(aim));
                }
            }

            std::cout << std::format(
                "  past ManyUnits' 64: {} units fired {} shots, the guest saw {} of them (under 64: {} of {}); the "
                "turrets held {} aims at them, the guest saw {} turrets' aims at them\n",
                firing, hostShots, guestShots, guestShotsUnder, hostShotsUnder, held,
                std::ranges::count_if(aimsSeen, [](const std::pair<int32_t, int32_t>& aim)
                                      { return aim.second >= MCMultiPlayer::MaxManyMovers; }));
            CHECK(firing > 0);
            CHECK(held > 0);
        }
    }

    /// <summary>
    /// Port-only (Redux HD): that a game (<paramref name="who"/>'s) saw the turrets and the Renegades' guards fight as the
    /// Renegades do: theirs at both teams' units and never at each other; the turrets the host captured for its side,
    /// the Inner Sphere (team 1), at the guest's and at the guards; a team's turrets never at their own team.
    /// </summary>
    void CheckRenegadesShots(std::string_view who, const MCRenegadesWatch& watch)
    {
        MCTest::Scope scope(std::format("{}'s game: {}", who, watch.Described()));
        const std::array<int32_t, ShotSideCount>& renegadeTurrets = watch.TurretShots[RenegadeShots];
        CHECK(renegadeTurrets[InnerSphereShots] > 0);
        CHECK(renegadeTurrets[ClanShots] > 0);
        CHECK_EQ(renegadeTurrets[RenegadeShots], 0);
        CHECK(watch.GuardShots[InnerSphereShots] > 0);
        CHECK(watch.GuardShots[ClanShots] > 0);
        CHECK_EQ(watch.GuardShots[RenegadeShots], 0);
        CHECK(watch.TurretShots[InnerSphereShots][ClanShots] > 0);
        CHECK(watch.TurretShots[InnerSphereShots][RenegadeShots] > 0);
        CHECK_EQ(watch.TurretShots[InnerSphereShots][InnerSphereShots], 0);
        CHECK_EQ(watch.TurretShots[ClanShots][ClanShots], 0);
    }

    /// <summary>
    /// Port-only (Redux HD): that a game (<paramref name="who"/>'s) saw a third side alongside team
    /// <paramref name="ally"/> (0 or 1) fight as that team: its guards never at it nor at side 3, no turret on side 3, a
    /// team's turrets never at their own team.
    /// </summary>
    void CheckAlliedShots(std::string_view who, const MCRenegadesWatch& watch, int32_t ally)
    {
        MCTest::Scope scope(std::format("{}'s game: {}", who, watch.Described()));
        const size_t friendly = ally == 0 ? InnerSphereShots : ClanShots;
        CHECK_EQ(watch.GuardShots[friendly], 0);
        CHECK_EQ(watch.GuardShots[RenegadeShots], 0);
        CHECK(std::ranges::all_of(watch.TurretShots[RenegadeShots], [](int32_t shots) { return shots == 0; }));
        CHECK_EQ(watch.TurretShots[InnerSphereShots][InnerSphereShots], 0);
        CHECK_EQ(watch.TurretShots[ClanShots][ClanShots], 0);
    }

    /// <summary>
    /// Port-only (Redux HD): both games' shots of the third side, the guest's from <paramref name="file"/>: as the
    /// Renegades' (<see cref="CheckRenegadesShots"/>), or alongside a team (<see cref="CheckAlliedShots"/>) and, between
    /// the two games, its guards' at that team's enemy.
    /// </summary>
    void CompareRenegades(const std::filesystem::path& file)
    {
        MCRenegadesWatch theirs;
        std::istringstream said(Heard(file));

        for (std::array<int32_t, ShotSideCount>& row : theirs.TurretShots)
        {
            for (int32_t& shots : row)
            {
                REQUIRE(said >> shots);
            }
        }

        for (int32_t& shots : theirs.GuardShots)
        {
            REQUIRE(said >> shots);
        }

        std::cout << std::format("  the guest's game saw: {}\n", theirs.Described());

        if (const std::optional<int32_t> ally = Forces().ThirdSide.Ally; ally.has_value())
        {
            const size_t enemy = *ally == 0 ? ClanShots : InnerSphereShots;
            CheckAlliedShots(HostName, RenegadesWatch, *ally);
            CheckAlliedShots(GuestName, theirs, *ally);
            CHECK(RenegadesWatch.GuardShots[enemy] + theirs.GuardShots[enemy] > 0);
            return;
        }

        CheckRenegadesShots(HostName, RenegadesWatch);
        CheckRenegadesShots(GuestName, theirs);
    }

    /// <summary>
    /// Destroys <paramref name="units"/> as weapon fire from this game's first unit does, on the server, which sends the
    /// hits to the other game.
    /// </summary>
    void Destroy(const std::vector<std::shared_ptr<MCMover>>& units)
    {
        for (const std::shared_ptr<MCMover>& unit : units)
        {
            MCWeaponShotInfo shot;
            const int32_t location = unit->ObjectClass == MCObjectClass::BattleMech ? MechCenterTorso : 0;

            for (int32_t shots = 0; shots < MostShots && unit->IsDisabled() == 0; ++shots)
            {
                shot.Init(Side(true).front(), 0, ShotDamage, location, 0.0f);
                unit->HandleWeaponHit(shot, 1);
            }

            CHECK(unit->IsDisabled() != 0);
        }
    }

    /// <summary>
    /// The match ended as its server ends it: the guest's units destroyed, its mission's script saying so; a map whose
    /// script goes on (its objectives are others) ended with neither side the winner, as a script's end is sent.
    /// </summary>
    void EndTheMatch()
    {
        const std::vector<std::shared_ptr<MCMover>> guests = Side(false);
        Destroy(guests);
        std::vector<std::shared_ptr<MCMover>> guards;
        std::ranges::copy_if(ComputerUnits(), std::back_inserter(guards),
                             [&guests](const std::shared_ptr<MCMover>& unit)
                             {
                                 return unit->GetTeam() == guests.front()->GetTeam() && unit->IsDisabled() == 0 &&
                                        unit->GetCommanderId() != MCForces::RenegadesCommander;
                             });

        // Port-only (Redux HD): the map's computer units fight for the guest's side, and its script counts them with it:
        // the side stands while they do.
        if (!guards.empty())
        {
            const float standing = Scenario()->RunningTime + ScriptEndSeconds;
            PlayTo("the side's computer units standing for it",
                   [standing] { return Over() || Scenario()->RunningTime >= standing; });
            CHECK(!Over());
            std::cout << std::format("  the guest's side stands by its {} computer units; they're destroyed too\n",
                                     guards.size());
            Destroy(guards);
        }

        // Port-only (Redux HD): a map's third side is no player's side, alongside a team or not: the script ends the match
        // with its guards standing.
        const int32_t standing = RenegadesStanding();
        const float until = Scenario()->RunningTime + ScriptEndSeconds;
        PlayTo("the script's end", [until] { return Over() || Scenario()->RunningTime >= until; });
        std::cout << (Over() ? std::format("  the script ended the match, result {}\n", ScenarioResult)
                             : std::string("  the script went on with a side gone: the test ends the match\n"));

        if (RenegadesWatch.Watching)
        {
            std::cout << std::format("  {} of the third side's guards stood as the guest's side fell\n", standing);
            CHECK(standing > 0);
            CHECK(Over());
        }

        if (!Over())
        {
            ScenarioResult = BothSidesLost;
            MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
        }
    }

    /// <summary>Port-only (Redux HD): the time limit --match-hold gives the Starbase's hold, in the match's seconds.</summary>
    std::optional<int32_t> HoldLimit()
    {
        return NumberOption(HoldOption, 1, StarbaseLimit - 1);
    }

    /// <summary>
    /// Port-only (Redux HD): the hold's tower, once found; weak, so the game's teardown frees it (a strong one would
    /// destroy it at exit, after the game's appearance lists).
    /// </summary>
    std::weak_ptr<MCGameObject> HoldTower;

    /// <summary>
    /// Port-only (Redux HD): the players' units as this game has them: each one's part, how far from the tower (meters),
    /// its pilot's order, and whether it's disabled; the tower's side and the chat page's lines.
    /// </summary>
    std::string DescribePlayers()
    {
        std::string text;

        for (const bool mine : {true, false})
        {
            for (const std::shared_ptr<MCMover>& unit : Side(mine))
            {
                const MCVector3D at = unit->GetPosition();
                const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
                text += std::format(" {} {:.0f}m order {}{};", unit->PartId,
                                    std::hypot(at.X - TowerX, at.Y - TowerY) / WorldUnitsPerMeter,
                                    pilot != nullptr ? std::to_underlying(pilot->CurTacOrder.Code) : -1,
                                    unit->IsDisabled() != 0 ? " disabled" : "");
            }
        }

        if (const std::shared_ptr<MCGameObject> tower = HoldTower.lock(); tower != nullptr)
        {
            text += std::format(" the tower {} side {}, captured {};", tower->PartId, tower->GetAlignment(),
                                tower->IsCaptured());
        }

        for (const MCGuiChatWindow::ChatLine& line : TacticalMap()->ChatWindow->ShownLines())
        {
            text += std::format(" \"{}\"", line.Text);
        }

        return std::format("at the match's second {:.0f}:{}", Scenario()->RunningTime, text);
    }

    /// <summary>Port-only (Redux HD): plays until <paramref name="done"/> as <see cref="PlayTo"/>, the match not to end first.</summary>
    void PlayToInHold(std::string_view what, const std::function<bool()>& done)
    {
        PlayTo(what, [&done] { return Over() || done(); });

        if (Over())
        {
            FAIL(std::format("the match ended, result {}, before {}; the players' units {}", ScenarioResult, what,
                             DescribePlayers()));
        }
    }

    /// <summary>Port-only (Redux HD): how far <paramref name="unit"/> stands from the pad's middle, in world units.</summary>
    float FromPad(MCMover& unit)
    {
        const MCVector3D at = unit.GetPosition();
        return std::hypot(at.X - PadX, at.Y - PadY);
    }

    /// <summary>
    /// Port-only (Redux HD): the Renegades' standing units whose MechWarriors' brains are named <paramref name="brain"/> (or
    /// begin so), by part id; a wave's too before the script brings it into play.
    /// </summary>
    std::vector<std::shared_ptr<MCMover>> RenegadesBy(std::string_view brain)
    {
        std::vector<std::shared_ptr<MCMover>> units;

        for (const std::shared_ptr<MCMover>& unit : ComputerUnits())
        {
            const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();

            if (unit->GetTeam() == RenegadesTeam() && unit->IsDisabled() == 0 && pilot != nullptr &&
                pilot->BrainStr.starts_with(brain))
            {
                units.push_back(unit);
            }
        }

        std::ranges::sort(units, {}, &MCMover::PartId);
        return units;
    }

    /// <summary>Port-only (Redux HD): whether the script has brought every unit of <paramref name="wave"/> into play.</summary>
    bool InPlay(std::span<const std::shared_ptr<MCMover>> wave)
    {
        return std::ranges::all_of(wave, [](const std::shared_ptr<MCMover>& unit) { return unit->GetExists() != 0; });
    }

    /// <summary>
    /// Port-only (Redux HD): sets <paramref name="units"/> down by the tower on its line to the pad's middle, the first
    /// <paramref name="meters"/> out (or further, on open ground), each next <see cref="AbreastMeters"/> past the last. On
    /// the server, whose moves the other game's units warp to (MCBattleMech: a move chunk far from where a mech stands).
    /// </summary>
    void SetDownByTower(const std::vector<std::shared_ptr<MCMover>>& units, float meters)
    {
        const float length = std::hypot(PadX - TowerX, PadY - TowerY);
        const float mostMeters = length / WorldUnitsPerMeter;
        const auto spotAt = [length](float out)
        {
            const float along = out * WorldUnitsPerMeter / length;
            return MCVector3D(TowerX + (PadX - TowerX) * along, TowerY + (PadY - TowerY) * along, 0.0f);
        };

        float out = meters;

        for (const std::shared_ptr<MCMover>& unit : units)
        {
            MCVector3D spot = spotAt(out);

            while (!GameMap().CellPassable(spot) && out < mostMeters)
            {
                out += OpenStepMeters;
                spot = spotAt(out);
            }

            REQUIRE(GameMap().CellPassable(spot));
            spot.Z = MCTerrain::GetTerrainElevation(spot);
            unit->SetPosition(spot);
            std::cout << std::format("  unit {} set down {:.0f} meters from the tower\n", unit->PartId, out);
            out += AbreastMeters;
        }
    }

    /// <summary>
    /// Port-only (Redux HD): <paramref name="units"/> set down again where they stood in <paramref name="start"/> (the
    /// match's units as the hold began), on the server.
    /// </summary>
    void SetBack(const std::vector<std::shared_ptr<MCMover>>& units, const std::vector<MCUnit>& start)
    {
        for (const std::shared_ptr<MCMover>& unit : units)
        {
            const auto was = std::ranges::find(start, unit->PartId, &MCUnit::PartId);
            REQUIRE(was != start.end());
            MCVector3D at = was->At;
            unit->SetPosition(at);
        }
    }

    /// <summary>Port-only (Redux HD): this player's units ordered to capture <paramref name="prize"/>, as a click on it orders.</summary>
    void OrderCapture(const std::shared_ptr<MCGameObject>& prize)
    {
        MCTacticalOrder capture;
        capture.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Capture, 0);
        capture.Target = prize;
        capture.MoveParams.WayPath.Mode[0] = 1;
        OrderMine(capture);
    }

    /// <summary>Port-only (Redux HD): the chat page's last line as the window keeps it (its colour codes first).</summary>
    std::string LastChatLine()
    {
        const std::vector<MCGuiChatWindow::ChatLine>& lines = TacticalMap()->ChatWindow->ShownLines();
        return lines.empty() ? std::string() : lines.back().Text;
    }

    /// <summary>
    /// Port-only (Redux HD): plays until <paramref name="tower"/> is on <paramref name="side"/> and the chat page's last line
    /// says so as this game's team (<paramref name="mine"/>) sees it.
    /// </summary>
    void PlayToTowerHeld(MCGameObject& tower, int32_t side, int32_t mine)
    {
        const std::string_view line = side == mine ? OursLine : TheirsLine;
        PlayToInHold(std::format("the tower held by side {}, \"{}\" on the chat page", side, line),
                     [&tower, side, line] { return tower.GetAlignment() == side && LastChatLine().ends_with(line); });
        std::cout << std::format("  the tower held by side {} at the match's second {:.0f}: \"{}\"\n", side,
                                 Scenario()->RunningTime, line);
    }

    /// <summary>Port-only (Redux HD): the hold's signal <paramref name="signal"/> for try <paramref name="attempt"/>.</summary>
    std::filesystem::path HoldSignal(const std::filesystem::path& folder, std::string_view signal, int32_t attempt)
    {
        return folder / std::format("{}{}", signal, attempt);
    }

    /// <summary>
    /// Port-only (Redux HD): of <paramref name="units"/> (by part id, how far from the pad's middle each stood), how many
    /// came more than a tile nearer it, standing or where they fell.
    /// </summary>
    size_t CameNearer(const std::map<int32_t, float>& units)
    {
        return static_cast<size_t>(std::ranges::count_if(
            units,
            [](const std::pair<const int32_t, float>& unit)
            {
                const auto mover = std::dynamic_pointer_cast<MCMover>(ObjectList()->FindObjectFromPart(unit.first));
                return mover != nullptr && FromPad(*mover) < unit.second - MCTerrain::MetersPerVertex;
            }));
    }

    /// <summary>Port-only (Redux HD): how far from the pad's middle each of <paramref name="units"/> stands, by part id.</summary>
    std::map<int32_t, float> FromPadByPart(std::span<const std::shared_ptr<MCMover>> units)
    {
        std::map<int32_t, float> from;

        for (const std::shared_ptr<MCMover>& unit : units)
        {
            from.emplace(unit->PartId, FromPad(*unit));
        }

        return from;
    }

    /// <summary>
    /// Port-only (Redux HD): the Starbase's hold as both teams play it, to the time limit --match-hold gives, the server's
    /// part done in the host's game: the pad's garrison destroyed as the host's 'Mechs would, and the patrols at the
    /// landings, where the teams' 'Mechs wait out the hold. The host's 'Mechs, set down by the tower, capture it with a
    /// player's order, walking into its walled yard through the gap; both games see it change side, each team's line on
    /// the chat page, and the alarm send its three
    /// groups toward the pad. The first wave three minutes on, in both games; the alarm's groups destroyed, as the
    /// holders would; the guest's capture refused with a guard set down by the tower, let through once no guard is near; the second wave three minutes after the first, the first on
    /// its way; and at time-out, the guest's team, holding the tower, wins.
    /// </summary>
    void Hold(const std::filesystem::path& folder)
    {
        const std::optional<int32_t> limit = HoldLimit();
        REQUIRE(limit.has_value());
        const bool server = MultiPlayer()->IsServer != 0;
        const int32_t mine = server ? HostSide : GuestSide;
        RenegadesMatch = RenegadesTeam() != nullptr;
        REQUIRE(RenegadesMatch);
        CHECK_EQ(Scenario()->TimeLimit, StarbaseLimit);
        Scenario()->TimeLimit = *limit;
        const MCVector3D towerAt(TowerX, TowerY, 0.0f);
        const std::shared_ptr<MCGameObject> tower = NearestRenegadesCaptureable(towerAt).first;
        REQUIRE(tower != nullptr);
        HoldTower = tower;
        std::cout << std::format(
            "  the tower: part {}, {:.0f} from where the script finds it; a guard blocks a capture "
            "within {:.0f} meters\n",
            tower->PartId, std::hypot(tower->GetPosition().X - TowerX, tower->GetPosition().Y - TowerY),
            BlockCaptureRange);
        const std::vector<std::shared_ptr<MCMover>> waves = RenegadesBy(WaveBrain);
        REQUIRE_EQ(waves.size(), WaveUnits * 2);
        const std::span<const std::shared_ptr<MCMover>> waveOne(waves.data(), WaveUnits);
        const std::span<const std::shared_ptr<MCMover>> waveTwo(waves.data() + WaveUnits, WaveUnits);
        CHECK(!InPlay(waveOne));
        CHECK(!InPlay(waveTwo));
        const std::vector<MCUnit> start = Units();

        if (server)
        {
            Destroy(RenegadesBy(GarrisonBrain));
            Destroy(RenegadesBy(PatrolBrain));
            SetDownByTower(Side(true), CapturersMeters);

            if (const std::shared_ptr<MCGameObject> blocker = tower->GetCaptureBlocker(HostSide); blocker != nullptr)
            {
                std::cout << std::format("  unit {} blocks the host's capture\n", blocker->PartId);
            }

            REQUIRE(tower->GetCaptureBlocker(HostSide) == nullptr);
            OrderCapture(tower);
            std::cout << std::format("  the players' units as the host's capture is ordered {}\n", DescribePlayers());
            const float look = Scenario()->RunningTime + RefusedSeconds;
            PlayToInHold("the capture's first seconds", [look, &tower]
                         { return Scenario()->RunningTime >= look || tower->GetAlignment() == HostSide; });
            std::cout << std::format("  the players' units {}\n", DescribePlayers());
        }

        PlayToTowerHeld(*tower, HostSide, mine);
        std::array<std::map<int32_t, float>, AlarmBrains.size()> alarm;

        for (size_t group = 0; group < AlarmBrains.size(); ++group)
        {
            alarm[group] = FromPadByPart(RenegadesBy(AlarmBrains[group]));
            CHECK(!alarm[group].empty());
        }

        if (server)
        {
            SetBack(Side(true), start);
        }

        PlayToInHold("the first wave", [&waveOne] { return InPlay(waveOne); });
        std::cout << std::format("  the first wave at the match's second {:.0f}\n", Scenario()->RunningTime);
        CHECK(!InPlay(waveTwo));
        CHECK(LastChatLine().ends_with(WaveLine));

        for (size_t group = 0; group < AlarmBrains.size(); ++group)
        {
            const size_t nearer = CameNearer(alarm[group]);
            std::cout << std::format("  the alarm's {} group: {} of {} came nearer the pad\n", AlarmBrains[group],
                                     nearer, alarm[group].size());
            CHECK(nearer > 0);
        }

        const std::map<int32_t, float> waveFrom = FromPadByPart(waveOne.subspan(1));

        if (server)
        {
            // The alarm's groups destroyed, as the team holding the pad would, before the guest's team comes at it.
            for (const std::string_view brain : AlarmBrains)
            {
                Destroy(RenegadesBy(brain));
            }

            SetDownByTower({waveOne.front()}, BlockCaptureRange * GuardShare);
            SetDownByTower(Side(false), CapturersMeters);
            REQUIRE(tower->GetCaptureBlocker(GuestSide) != nullptr);
            Say(HoldSignal(folder, HoldCaptureSignal, BlockedTry), "1");
            const std::filesystem::path ordered = HoldSignal(folder, HoldOrderedSignal, BlockedTry);
            PlayToInHold("the guest's first capture order", [&ordered] { return std::filesystem::exists(ordered); });
            const float refused = Scenario()->RunningTime + RefusedSeconds;
            PlayToInHold("the refused capture's wait", [refused] { return Scenario()->RunningTime >= refused; });
            std::cout << std::format("  the players' units after the refused capture {}\n", DescribePlayers());
            CHECK_EQ(tower->GetAlignment(), HostSide);

            // Every guard near enough to block it destroyed.
            for (size_t guards = 0; guards < ComputerUnits().size(); ++guards)
            {
                const std::shared_ptr<MCGameObject> guard = tower->GetCaptureBlocker(GuestSide);

                if (guard == nullptr)
                {
                    break;
                }

                Destroy({std::static_pointer_cast<MCMover>(guard)});
            }

            REQUIRE(tower->GetCaptureBlocker(GuestSide) == nullptr);
            Say(HoldSignal(folder, HoldCaptureSignal, ClearTry), "1");
        }
        else
        {
            // Each try once this game sees what the host's did: a guard by the tower, then none.
            for (const int32_t attempt : {BlockedTry, ClearTry})
            {
                const std::filesystem::path word = HoldSignal(folder, HoldCaptureSignal, attempt);
                const bool guarded = attempt == BlockedTry;
                PlayToInHold(std::format("the host's word for capture try {}, {} by the tower", attempt,
                                         guarded ? "a guard" : "no guard"),
                             [&word, &tower, guarded]
                             {
                                 return std::filesystem::exists(word) &&
                                        (tower->GetCaptureBlocker(GuestSide) != nullptr) == guarded;
                             });
                CHECK_EQ(tower->GetAlignment(), HostSide);
                OrderCapture(tower);
                Say(HoldSignal(folder, HoldOrderedSignal, attempt), "1");
            }
        }

        PlayToTowerHeld(*tower, GuestSide, mine);

        if (server)
        {
            SetBack(Side(false), start);
        }

        PlayToInHold("the second wave", [&waveTwo] { return InPlay(waveTwo); });
        std::cout << std::format(
            "  the second wave at the match's second {:.0f}; {} of the first's came nearer the pad\n",
            Scenario()->RunningTime, CameNearer(waveFrom));
        CHECK(LastChatLine().ends_with(WaveLine));
        CHECK(CameNearer(waveFrom) > 0);

        PlayTo("the time limit's result", Over);
        std::cout << std::format("  the match ended at its second {:.0f}, result {}\n", Scenario()->RunningTime,
                                 ScenarioResult);
        CHECK_EQ(ScenarioResult, ClanWon);
    }

    /// <summary>
    /// The host's minute's battle (<see cref="Battle"/>), then the units, the computer units and the Renegades' shots
    /// against what the guest's game saw, in <paramref name="folder"/>, and the match ended.
    /// </summary>
    void HostBattle(const std::filesystem::path& folder)
    {
        ChatLeg(folder);
        const std::vector<MCUnit> end = Battle();
        CheckLatencyLine();

        if (!Over())
        {
            const std::filesystem::path guestUnits = folder / GuestUnitsFile;
            PlayTo("the guest's units", [&guestUnits] { return std::filesystem::exists(guestUnits) || Over(); });

            if (!Over())
            {
                CompareUnits(guestUnits, end);
                CompareBuildings(folder / GuestBuildingsFile);

                if (!Watch.Start.empty())
                {
                    CompareComputerUnits(folder / GuestComputerFile);
                }

                if (RenegadesWatch.Watching)
                {
                    CompareRenegades(folder / GuestRenegadesFile);
                }

                EndTheMatch();
            }
        }
        else if (RenegadesWatch.Watching)
        {
            // Port-only (Redux HD): the third side ended the battle, a players' team gone to its guards and turrets: the
            // script ended the match with guards standing.
            const int32_t standing = RenegadesStanding();
            std::cout << std::format("  {} of the third side's guards stand\n", standing);
            CHECK(standing > 0);
            const std::filesystem::path guestSaw = folder / GuestRenegadesFile;
            PlayTo("the guest's shots seen", [&guestSaw] { return std::filesystem::exists(guestSaw); });
            CompareRenegades(guestSaw);

            if (!Watch.Start.empty())
            {
                CompareComputerUnits(folder / GuestComputerFile);
            }
        }
    }

    /// <summary>
    /// Port-only (Redux HD): the match's report, as <paramref name="reports"/> have it: its network's part has the round
    /// trips to the other game and, a guest's, its launcher's way there (its room joined at this computer's address) and
    /// the times of the move orders it gave; a host's none of these. Nothing in it says who the other player is.
    /// </summary>
    void CheckNetworkReported(const MCReportsTest::MCFakeReports& reports, bool server)
    {
        const auto match = std::ranges::find_if(reports.Log->Requests, [](const auto& request)
                                                { return request.second.contains(R"("kind":"match")"); });
        REQUIRE(match != reports.Log->Requests.end());
        const std::string& report = match->second;
        const size_t start = report.find(R"("network":)");
        REQUIRE(start != std::string::npos);
        const std::string network = report.substr(start, report.find(R"(,"menus":)", start) - start);
        std::cout << std::format("  reported: {}\n", network);
        CHECK(network.contains(R"("roundTrips":[{"count":)"));
        CHECK_EQ(network.contains(R"("route":"launcher")"), !server);
        CHECK_EQ(network.contains(R"("orderAnswers":{"count":)"), !server);
        CHECK_EQ(network.contains(R"("orderMoves":{"count":)"), !server);
        CHECK(!report.contains(HostName));
        CHECK(!report.contains(GuestName));
        CHECK(!report.contains("127.0.0.1"));
    }

    /// <summary>The guest's game: joins the host's room, plays, and says where its game has the match's units.</summary>
    void PlayAsGuest(const std::filesystem::path& folder, std::string_view port)
    {
        HostEnded = folder / HostEndedSignal;
        REQUIRE(MCTestGame::StartLogistics());
        MCReportsTest::MCFakeReports reports;
        MCReportsTest::StartReporting(reports);
        // Port-only (Redux HD): the host's map, made here too.
        std::optional<MCThirdSideMap> made;
        MakeThirdSideMap(made);
        MCTestGuest::OpenLan();
        PlayTo("the host's room", [&folder] { return std::filesystem::exists(folder / HostingSignal); });
        MCTestGuest::JoinFromLan(port, GuestName);
        IntoTheBattle();
        MCTelemetry::Frame(ReportedPlayMilliseconds);

        // Port-only (Redux HD): the Starbase's hold in place of the minute's battle.
        if (HoldLimit().has_value())
        {
            Hold(folder);
            Say(folder / GuestPlacesFile, Leave());
            return;
        }

        ChatLeg(folder);
        const std::vector<MCUnit> end = Battle();
        CheckLatencyLine();

        // Port-only (Redux HD): what it saw of the computer units and the third side, however the battle ended (they
        // may end it); the computer units' first, for the host waits on the third side's.
        Say(folder / GuestComputerFile, Watch.Said());

        if (RenegadesWatch.Watching)
        {
            Say(folder / GuestRenegadesFile, RenegadesWatch.Said());
        }

        if (!Over())
        {
            Say(folder / GuestBuildingsFile, DescribeBuildings());
            SayUnits(folder / GuestUnitsFile, end);
        }

        Say(folder / GuestPlacesFile, Leave());
        CheckNetworkReported(reports, false);
    }

    /// <summary>
    /// Says this game's test is over when it ends, so a test that fails doesn't leave the other games waiting for it.
    /// </summary>
    struct MCHostEnd
    {
        std::filesystem::path Signal;
        ~MCHostEnd() { std::ofstream(Signal).put('1'); }
    };

    /// <summary>A player's place in a match's room: its name, its team and its place on it.</summary>
    struct MCPlaceInRoom
    {
        std::string_view Name;
        int8_t Team = MCRoomModel::Team1;
        int8_t Slot = 0;
    };

    /// <summary>
    /// The host's room, the menus up: on the loopback at <paramref name="port"/>, for <paramref name="players"/>, its
    /// guests' games told (<see cref="HostingSignal"/>).
    /// </summary>
    void OpenRoom(const std::filesystem::path& folder, std::string_view port, int32_t players)
    {
        GBetterPathfinding = HostsBetterPathfinding ? 1 : 0;
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", port), HostName, GameName, players);
        PlayTo("the room", MCTestGuest::InRoom);
        std::ofstream(folder / HostingSignal).put('1');
    }

    /// <summary>
    /// Waits for player <paramref name="name"/>'s game in this one's room, and in the group the host's inquiries go to,
    /// unless <paramref name="ended"/> says the other games are gone.
    /// </summary>
    void WaitForGuest(std::string_view name, const std::function<bool()>& ended = [] { return false; })
    {
        PlayTo(std::format("{}'s game", name), [&] { return MCTestGuest::PlayerNamed(name) != nullptr || ended(); });
        REQUIRE(MCTestGuest::PlayerNamed(name) != nullptr);
        const uint32_t guest = MCTestGuest::PlayerNamed(name)->Id;
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        PlayTo(std::format("{} in the room", name),
               [&]
               {
                   const std::shared_ptr<MCFidpGroup> everyone = manager.GetGroup(MultiPlayer()->AllPlayerGroupID);
                   return MCTestGuest::RoomShowsReady(guest) && everyone != nullptr &&
                          std::ranges::contains(everyone->Players, guest);
               });
    }

    /// <summary>The host puts each player of <paramref name="places"/> in its place.</summary>
    void PutInPlaces(std::span<const MCPlaceInRoom> places)
    {
        for (const MCPlaceInRoom& place : places)
        {
            const std::shared_ptr<MCFidpPlayer> player = MCTestGuest::PlayerNamed(place.Name);
            REQUIRE(player != nullptr);
            GlobalLog()->Room.Assign(player->Id, place.Team, place.Slot);
        }
    }

    /// <summary>The room ready to begin: its map's file and the game's data checked the same in every game.</summary>
    void WaitForDataCheck()
    {
        const MCRoomModel& room = GlobalLog()->Room;
        PlayTo("the map's data check", [&room] { return room.CanStart && MCTestGuest::DialogText().empty(); });
        CHECK(!room.MissionFile.empty());
    }

    /// <summary>The host's BEGIN PLANNING, once its room offers it, <paramref name="inRoom"/> done first if any.</summary>
    void BeginPlanning(const std::function<void()>& inRoom = {})
    {
        const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
        REQUIRE(screen);
        PlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });

        if (inRoom)
        {
            inRoom();
        }

        screen->PressBegin();
    }

    /// <summary>
    /// The host's way to a two-player match's planning, the menus up: a room on the loopback at <paramref name="port"/>,
    /// the guest's game (<paramref name="ann"/>) in it, a side each, <paramref name="map"/> picked, its data the same on
    /// both, <paramref name="inRoom"/> done if any, then BEGIN PLANNING.
    /// </summary>
    void RoomToPlanning(const std::filesystem::path& folder, std::string_view port, std::string_view map,
                        MCTestGuest::PeerProcess& ann, const std::function<void()>& inRoom = {})
    {
        constexpr auto Places =
            std::to_array<MCPlaceInRoom>({{.Name = HostName}, {.Name = GuestName, .Team = MCRoomModel::Team2}});
        OpenRoom(folder, port, Players);
        WaitForGuest(GuestName, [&ann] { return ann.Ended(); });
        PutInPlaces(Places);
        GlobalLog()->Room.ChooseMission(std::string(map));
        WaitForDataCheck();
        BeginPlanning(inRoom);
    }

    /// <summary>A guest's way into that room as <paramref name="name"/>, the menus up.</summary>
    void JoinToPlanning(const std::filesystem::path& folder, std::string_view port, std::string_view name = GuestName)
    {
        MCTestGuest::OpenLan();
        PlayTo("the host's room", [&folder] { return std::filesystem::exists(folder / HostingSignal); });
        MCTestGuest::JoinFromLan(port, name);
    }

    /// <summary>How a match between two games ends, played by each game's player (the tests below).</summary>
    enum class MCEnding : uint8_t
    {
        /// <summary>Both choose REMATCH on their results.</summary>
        Rematch,
        /// <summary>The host quits the game on its results; the guest chooses REMATCH, then DONE.</summary>
        HostQuits,
        /// <summary>The host chooses DONE on its results; the guest chooses REMATCH.</summary>
        HostDone,
        /// <summary>The guest quits the game on its results; the host chooses DONE.</summary>
        GuestQuits,
        /// <summary>The host's game drops on the results without a word, as a crash or a lost connection leaves it.</summary>
        HostDrops,
        /// <summary>The host's game drops in the battle; the guest plays on and ends the match.</summary>
        HostDropsInBattle,
        /// <summary>The guest leaves the battle by its pause's ABORT; each goes on from its results by DONE.</summary>
        GuestAborts,
    };

    /// <summary>The games' words to each other: the guest's results are up; the host has done its part; the guest has.</summary>
    constexpr std::string_view GuestResultsSignal = "guest-results";
    constexpr std::string_view HostActedSignal = "host-acted";
    constexpr std::string_view GuestActedSignal = "guest-acted";
    /// <summary>The battle's seconds before it ends.</summary>
    constexpr float EndingBattleSeconds = 4.0f;

    /// <summary>
    /// Waits for <paramref name="file"/> without running a frame, this game gone, unless <paramref name="ended"/> says the
    /// other games are too: whether it came.
    /// </summary>
    bool WordFromGone(const std::filesystem::path& file, const std::function<bool()>& ended = [] { return false; })
    {
        const auto deadline = std::chrono::steady_clock::now() + MCTwoGames::PeerWait;

        while (!std::filesystem::exists(file))
        {
            if (std::chrono::steady_clock::now() >= deadline || ended())
            {
                return std::filesystem::exists(file);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        return true;
    }

    /// <summary>This game's links closed without a word, as a crash or a lost connection leaves them.</summary>
    void DropLinks()
    {
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        manager.HandsOn = true;
        REQUIRE(manager.LeaveSession());
    }

    /// <summary>The results on this game's screen, the match's.</summary>
    MCResultsScreen& ResultsUp()
    {
        PlayTo("the results", [] { return Over() && Mission()->ResultsUp(); });
        const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
        REQUIRE(results.has_value());
        return *results;
    }

    /// <summary>DONE on the results: the LAN games, the battle gone.</summary>
    void DoneToTheGames(MCResultsScreen& results)
    {
        results.MoveOn();
        PlayTo("the LAN games", [] { return MCTestGuest::OnLan(); });
        CHECK(Scenario() == nullptr);
    }

    /// <summary>REMATCH on the results: the room again, the battle gone.</summary>
    void RematchToTheRoom(MCResultsScreen& results)
    {
        PlayTo("REMATCH offered", [&results] { return results.RematchShown(); });
        results.Rematch();
        PlayTo("the room again", [] { return GlobalLog() != nullptr && MCTestGuest::InRoom(); });
        CHECK(Scenario() == nullptr);
    }

    /// <summary>
    /// The host's part of a match's ending <paramref name="ending"/>, from its planning, <paramref name="inBattle"/> done
    /// if any once both are in the battle.
    /// </summary>
    void EndAsHost(const std::filesystem::path& folder, MCEnding ending, MCTestGuest::PeerProcess& ann,
                   const std::function<void()>& inBattle = {})
    {
        IntoTheBattle();
        PlayTo("the guest's battle",
               [&] { return std::filesystem::exists(folder / GuestInBattleSignal) || ann.Ended(); });

        if (inBattle)
        {
            inBattle();
        }

        PlayToSecond(ScenarioTime + EndingBattleSeconds);
        const auto guestActed = [&] { return std::filesystem::exists(folder / GuestActedSignal) || ann.Ended(); };

        if (ending == MCEnding::HostDropsInBattle)
        {
            DropLinks();
            Say(folder / HostActedSignal, "1");
            CHECK(WordFromGone(folder / GuestActedSignal));
            return;
        }

        if (ending != MCEnding::GuestAborts)
        {
            ScenarioResult = BothSidesLost;
            MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
        }

        MCResultsScreen& results = ResultsUp();
        PlayTo("the guest's results",
               [&] { return std::filesystem::exists(folder / GuestResultsSignal) || ann.Ended(); });

        switch (ending)
        {
            case MCEnding::Rematch:
            {
                RematchToTheRoom(results);
                PlayTo("the guest in the room",
                       []
                       {
                           return MCTestGuest::PlayerNamed(GuestName) != nullptr &&
                                  MCTestGuest::RoomShows(MCTestGuest::PlayerNamed(GuestName)->Id);
                       });
                Say(folder / HostActedSignal, "1");
                PlayTo("the guest's room", guestActed);
                break;
            }
            case MCEnding::HostQuits:
            {
                StopGame();
                Say(folder / HostActedSignal, "1");
                CHECK(WordFromGone(folder / GuestActedSignal));
                break;
            }
            case MCEnding::HostDone:
            {
                DoneToTheGames(results);
                Say(folder / HostActedSignal, "1");
                PlayTo("the guest's room", guestActed);
                break;
            }
            case MCEnding::HostDrops:
            {
                DropLinks();
                Say(folder / HostActedSignal, "1");
                CHECK(WordFromGone(folder / GuestActedSignal));
                break;
            }
            case MCEnding::GuestQuits:
            {
                PlayTo("the guest gone", guestActed);
                DoneToTheGames(results);
                break;
            }
            case MCEnding::GuestAborts:
                DoneToTheGames(results);
                break;
            case MCEnding::HostDropsInBattle:
                break;
        }
    }

    /// <summary>The guest's part of a match's ending <paramref name="ending"/>, from its planning.</summary>
    void EndAsGuest(const std::filesystem::path& folder, MCEnding ending)
    {
        IntoTheBattle();
        Say(folder / GuestInBattleSignal, "1");
        const auto hostActed = [&folder] { return std::filesystem::exists(folder / HostActedSignal); };

        if (ending == MCEnding::HostDropsInBattle)
        {
            PlayTo("the host's game gone", hostActed);
        }
        else if (ending == MCEnding::GuestAborts)
        {
            PlayToSecond(ScenarioTime + EndingBattleSeconds);
            // As the pause's ABORT MISSION in a match (MCPauseScreen::LeaveMission).
            Mission()->EndScenarioRequested = -1;
            ScenarioResult = BothSidesLost;
        }

        MCResultsScreen& results = ResultsUp();
        Say(folder / GuestResultsSignal, "1");

        switch (ending)
        {
            case MCEnding::Rematch:
            {
                RematchToTheRoom(results);
                PlayTo("the host in the room", hostActed);
                break;
            }
            case MCEnding::HostQuits:
            case MCEnding::HostDrops:
            {
                PlayTo("the host's game gone", hostActed);
                DoneToTheGames(results);
                break;
            }
            case MCEnding::HostDone:
                RematchToTheRoom(results);
                break;
            case MCEnding::GuestQuits:
                StopGame();
                break;
            case MCEnding::HostDropsInBattle:
            case MCEnding::GuestAborts:
                DoneToTheGames(results);
                break;
        }

        Say(folder / GuestActedSignal, "1");
    }

    // ---- the talk ----

    /// <summary>
    /// What's said on a match's way, in order: in the room, by this game itself there, in the planning, in the battle.
    /// </summary>
    constexpr std::string_view RoomLine = "Lasers only on my side.";
    constexpr std::string_view GameLine = "Cal is back in the room.";
    constexpr std::string_view GuestRoomLine = "Fine by me.";
    constexpr std::string_view PlanLine = "Mine are in the drop.";
    constexpr std::string_view BattleLine = "See you at the bridge.";
    /// <summary>
    /// Said by the host with TEAM at each step before the line to all: with nobody else on its team, to nobody, and never
    /// the guest's to read. (BattleTeamLine is said to a team mate in the match of three.)
    /// </summary>
    constexpr std::string_view RoomTeamLine = "We take the north ramp.";
    constexpr std::string_view PlanTeamLine = "I bring the scouts.";
    constexpr std::string_view BattleTeamLine = "Ambush at the gate.";
    constexpr std::string_view AgainTeamLine = "The south ramp now.";
    /// <summary>Said to all in the room again.</summary>
    constexpr std::string_view AgainLine = "One more?";
    /// <summary>Typed in the room to the team and never sent, and in the planning to all.</summary>
    constexpr std::string_view HalfLine = "Hold the";
    /// <summary>The chat boxes' switch's choices: TEAM, then ALL.</summary>
    constexpr int TeamChoice = 0;
    constexpr int AllChoice = 1;

    /// <summary>
    /// The test's own lines in this game's chat, in order, as the menus read them, without what the match says itself.
    /// </summary>
    std::vector<std::string> Talk()
    {
        constexpr std::array Lines = {RoomLine,     GameLine,     GuestRoomLine,  PlanLine,      BattleLine, HalfLine,
                                      RoomTeamLine, PlanTeamLine, BattleTeamLine, AgainTeamLine, AgainLine};
        std::vector<std::string> said;

        for (const MCChatView::MCLine& line : MCChatView::Read(MultiPlayer()->Chat))
        {
            if (std::ranges::any_of(Lines, [&line](std::string_view text) { return line.Text.contains(text); }))
            {
                said.push_back(line.Text);
            }
        }

        return said;
    }

    /// <summary>Whether this game's chat says it waited for the host's (MCMultiPlayer::WatchHost), as the game's own line.</summary>
    bool WaitedForHost()
    {
        return std::ranges::any_of(MCChatView::Read(MultiPlayer()->Chat),
                                   [text = std::format("Waiting for {}'s game.", HostName)](
                                       const MCChatView::MCLine& line) { return line.Game && line.Text == text; });
    }

    /// <summary>The document's <paramref name="id"/> on <paramref name="screen"/>.</summary>
    Rml::Element& OnPage(const MCRmlScreen& screen, const char* id)
    {
        Rml::Element* element = MCTestGuest::ElementOf(screen, id);
        REQUIRE(element != nullptr);
        return *element;
    }

    /// <summary>What's typed in the chat box <paramref name="id"/> of <paramref name="screen"/>.</summary>
    std::string TypedIn(const MCRmlScreen& screen, const char* id)
    {
        return OnPage(screen, id).GetAttribute<Rml::String>("value", "");
    }

    /// <summary>
    /// <see cref="HalfLine"/> typed in the chat box <paramref name="say"/>, for the readers <paramref name="choice"/>
    /// picks at <paramref name="to"/>.
    /// </summary>
    void TypeHalf(const MCRmlScreen& screen, const char* say, const char* to, int choice)
    {
        MCRmlKit::SetChoice(OnPage(screen, to), choice);
        OnPage(screen, say).Focus();
        MCTestGuest::RealType(HalfLine);
        PlayFrame();
        PlayFrame();
        REQUIRE_EQ(TypedIn(screen, say), std::string(HalfLine));
    }

    /// <summary>With --shots: the whole window as <paramref name="name"/>.</summary>
    void ShootTalk(std::string_view name)
    {
        if (const auto shots = MCTest::Option("shots"); shots.has_value())
        {
            PlayFrame();
            PlayFrame();
            CHECK(MCTestGame::SaveWholeWindow(MCFileSystem::FromUtf8(*shots) / std::format("{}.png", name)));
        }
    }

    /// <summary>
    /// <paramref name="line"/> typed in CLASSIC's battle chat, its box open, with TEAM pressed in (<paramref name="toTeam"/>)
    /// or out, and entered.
    /// </summary>
    void TypeInOpenBox(std::string_view line, bool toTeam)
    {
        TacticalMap()->ChatWindow->ChatInput->TeamButton->Pushed = toTeam;

        for (const char letter : line)
        {
            MCScreenInput::SendKey(static_cast<uint8_t>(letter));
        }

        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        PlayFrame();
    }

    /// <summary>The same (<see cref="TypeInOpenBox"/>), <paramref name="line"/> in this game's talk so.</summary>
    void SayInOpenBox(std::string_view line, bool toTeam)
    {
        TypeInOpenBox(line, toTeam);
        const std::vector<std::string> talk = Talk();
        REQUIRE(!talk.empty());
        CHECK_EQ(talk.back(), std::string(line));
        CHECK_EQ(MCChatView::Read(MultiPlayer()->Chat).back().Team, toTeam);
    }

    /// <summary>
    /// The host in the battle: the talk from the room and the planning on CLASSIC's chat page, the newest at its foot, the
    /// game's line in a colour of its own rather than the line before it's; then TEAM pressed in with nobody else on the
    /// team, which says nothing and comes out again, and a line said to all.
    /// </summary>
    void TalkInBattle()
    {
        using MCGuiLine = MCGuiChatWindow::ChatLine;
        const std::vector<std::string> before = {std::string(RoomLine), std::string(GameLine),
                                                 std::string(GuestRoomLine), std::string(PlanLine)};
        CHECK_EQ(Talk(), before);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        PlayFrame();
        const std::vector<MCGuiLine> shown = TacticalMap()->ChatWindow->ShownLines();
        CHECK(std::ranges::contains(shown, MCGuiChatWindow::NoticeLine(GameLine), &MCGuiLine::Text));
        CHECK(std::ranges::any_of(shown, [](const MCGuiLine& line) { return line.Text.ends_with(PlanLine); }));
        ShootTalk("chat 1 classic battle");

        TypeInOpenBox(BattleTeamLine, true);
        CHECK_EQ(Talk(), before);
        CHECK(!TacticalMap()->ChatWindow->ChatInput->TeamButton->Pushed);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        PlayFrame();
        SayInOpenBox(BattleLine, false);
        ShootTalk("chat 2 classic battle, a line said");
        // MODERN's deck, for its picture.
        TacticalInterface()->SetStyle(MCInterfaceStyle::Modern);
        ShootTalk("chat 3 modern battle");
        TacticalInterface()->SetStyle(MCInterfaceStyle::Classic);
        // This game stands still, as one hung does: the guest's says it's waiting for it (WaitedForHost).
        constexpr std::chrono::milliseconds Hung{MCMultiPlayer::HostSilentMs + 1500};
        std::this_thread::sleep_for(Hung);
        CHECK(!WaitedForHost());
    }

    /// <summary>
    /// A match's talk from its room to its room again, between two games: the host's game this one, or the guest's. The
    /// host hosts another room then.
    /// </summary>
    void PlayTalk(std::string_view port)
    {
        const MCTestGame::SaveGameCleanup saves;
        const std::vector<std::string> guestsTalk = {std::string(RoomLine), std::string(GuestRoomLine),
                                                     std::string(PlanLine), std::string(BattleLine),
                                                     std::string(AgainLine)};

        if (const auto shared = MCTest::Option(GuestFolderOption); shared.has_value())
        {
            const std::filesystem::path folder = MCFileSystem::FromUtf8(*shared);
            HostEnded = folder / HostEndedSignal;
            REQUIRE(MCTestGame::StartLogistics());
            JoinToPlanning(folder, port);
            PlayTo("the host's line", [] { return std::ranges::contains(Talk(), RoomLine); });
            MCChatView::Say(GuestRoomLine, false);
            EndAsGuest(folder, MCEnding::Rematch);
            // Back in the room, by a session of its own: what was said to all, nothing half typed, and nothing the other
            // team said to its own.
            PlayTo("the host's line again", [] { return std::ranges::contains(Talk(), AgainLine); });
            CHECK_EQ(Talk(), guestsTalk);
            CHECK(WaitedForHost());
            return;
        }

        MCScratchFolder folder("mc_tests_talk", port);
        MCTestGuest::PeerProcess ann(GuestName,
                                     {{std::string(GuestFolderOption), MCFileSystem::ToUtf8(folder.Path())}});
        struct MCHostEnd
        {
            std::filesystem::path Signal;
            ~MCHostEnd() { std::ofstream(Signal).put('1'); }
        } const ended{folder.Path() / HostEndedSignal};
        REQUIRE(MCTestGame::StartLogistics());
        std::vector<std::string> talk = {std::string(RoomLine), std::string(GameLine), std::string(GuestRoomLine)};

        // In the room: a line each, the host's first to a team of one, which nobody gets, one of the game's own, and half a
        // line.
        RoomToPlanning(folder.Path(), port, DefaultMap, ann,
                       [&talk]
                       {
                           const MCGuiHandle<MCRoomScreen> room = RoomScreen();
                           room->Say(RoomTeamLine, true);
                           room->Say(RoomLine, false);
                           const MCOptionalRef<MCLogChat> chat = MenusChat();
                           REQUIRE(chat.has_value());
                           chat->get().AddLine(GameLine);
                           PlayTo("the guest's line", [] { return std::ranges::contains(Talk(), GuestRoomLine); });
                           CHECK_EQ(Talk(), talk);
                           TypeHalf(*room, "say", "to", TeamChoice);
                       });

        // Its planning: the talk there, the box its own; a line said, and half a one for everyone.
        PlayTo("the match's briefing", [] { return MCCampaignMenu::Shown(); });
        MCCampaignScreen& planning = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);
        PlayFrame();
        CHECK_EQ(Talk(), talk);
        CHECK(TypedIn(planning, "say-brief").empty());
        MCChatView::Say(PlanTeamLine, true);
        MCChatView::Say(PlanLine, false);
        talk.emplace_back(PlanLine);
        TypeHalf(planning, "say-brief", "to-brief", AllChoice);

        // The battle, the results, and the room again, a session of its own.
        EndAsHost(folder.Path(), MCEnding::Rematch, ann, TalkInBattle);
        talk.emplace_back(BattleLine);
        const MCGuiHandle<MCRoomScreen> room = RoomScreen();
        REQUIRE(room);
        PlayFrame();
        CHECK_EQ(Talk(), talk);

        // The guest on its team again: a line to the host's, nobody's, and one to all.
        PlayTo("the guest again",
               [&ann]
               {
                   const std::shared_ptr<MCFidpPlayer> guest = MCTestGuest::PlayerNamed(GuestName);
                   return ann.Ended() ||
                          (guest != nullptr && std::ranges::contains(GlobalLog()->Room.Team2Players, guest->Id) &&
                           MCTestGuest::RoomShowsReady(guest->Id));
               });
        room->Say(AgainTeamLine, true);
        room->Say(AgainLine, false);
        talk.emplace_back(AgainLine);
        CHECK(ann.Passed());
        CHECK_EQ(Talk(), talk);
        PlayFrame();
        const std::vector<std::string> shown = room->Seen().Chat;

        for (const std::string& line : talk)
        {
            const MCTest::Scope scope(line);
            CHECK(std::ranges::any_of(shown, [&line](const std::string& text) { return text.contains(line); }));
        }

        // What was half typed went as the match started, its TEAM with it.
        CHECK(TypedIn(*room, "say").empty());
        CHECK_EQ(MCRmlKit::Choice(OnPage(*room, "to")), AllChoice);
        ShootTalk("chat 4 modern room again");

        // Another room: nothing of this one's.
        MCTestGuest::PressInRoom("leave");
        PlayTo("the LAN games", [] { return MCTestGuest::OnLan(); });
        MCTestGuest::HostFromLan(std::format("127.0.0.1:{}", port), HostName, "Another room", Players);
        PlayTo("another room", MCTestGuest::InRoom);
        PlayFrame();
        CHECK(Talk().empty());
        CHECK(RoomScreen()->Seen().Chat.empty());
    }

    /// <summary>A match between two games ended <paramref name="ending"/>'s way: the host's game this one, or the guest's.</summary>
    void PlayEnding(MCEnding ending, std::string_view port)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::SaveGameCleanup saves;

        if (const auto shared = MCTest::Option(GuestFolderOption); shared.has_value())
        {
            const std::filesystem::path folder = MCFileSystem::FromUtf8(*shared);
            HostEnded = folder / HostEndedSignal;
            REQUIRE(MCTestGame::StartLogistics());
            JoinToPlanning(folder, port);
            EndAsGuest(folder, ending);
            return;
        }

        MCScratchFolder folder("mc_tests_match", port);
        MCTestGuest::PeerProcess ann(GuestName,
                                     {{std::string(GuestFolderOption), MCFileSystem::ToUtf8(folder.Path())}});
        const MCHostEnd ended{folder.Path() / HostEndedSignal};
        REQUIRE(MCTestGame::StartLogistics());
        RoomToPlanning(folder.Path(), port, DefaultMap, ann);
        EndAsHost(folder.Path(), ending, ann);
        CHECK(ann.Passed());
    }
}

/// <summary>A match map's ready-made force may name a 'Mech version the game never had (the fan map GSKothDM's Loki).</summary>
TEST_CASE_ISOLATED("logistics: a mech version the game never had is its mech's standard one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    CHECK_EQ(MCLogMechList::ProfileOrStandard("PM205101"), std::string("PM205100"));
    CHECK_EQ(MCLogMechList::ProfileOrStandard("PM204101"), std::string("PM204101"));
    CHECK_EQ(MCLogMechList::ProfileOrStandard("PM205100"), std::string("PM205100"));
}

/// <summary>
/// Two games play a LAN match, the guest's this test in its role: the host's room on the loopback, the map's data
/// checked on both, each player's 'Mechs bought and dropped, the load, a minute's battle (the units sent at each
/// other's, standing at its end in the same places on both), the guest's units destroyed and the match ended, the same
/// results on both, and each back at the LAN games. Port-only (Redux HD): on a map with the Renegades
/// (MCMatchFeature::Renegades, --match-map), both games see their turrets and guards fire at both teams and never at each
/// other, turret controls the host captures turn their turrets on the guest's side and the guards, the match end with
/// guards standing, and the Renegades' line in the results. With --match-third-side, the map's third side named and
/// alongside a team or both teams' enemy (MCThirdSideMap): its units on that side, the owner line and the results' line
/// under its name, its dots on the minimap in its colour; none of it on 1998's maps. With --match-hold, the Starbase's
/// hold in place of the battle (Hold). Each game's report of the match has its network's part (CheckNetworkReported).
/// </summary>
TEST_CASE_ISOLATED("game: two games play a LAN match, from the room to the results and back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string port(MCTest::Option(PortOption).value_or(DefaultPort));
    const std::string map(MCTest::Option(MapOption).value_or(DefaultMap));

    if (const auto folder = MCTest::Option(GuestFolderOption); folder.has_value())
    {
        PlayAsGuest(MCFileSystem::FromUtf8(*folder), port);
        return;
    }

    MCScratchFolder folder("mc_tests_match", port);
    // Before this game opens its sockets, which the peer would hold too.
    MCTestGuest::PeerProcess ann(GuestName, {{std::string(GuestFolderOption), MCFileSystem::ToUtf8(folder.Path())}});
    const MCHostEnd ended{folder.Path() / HostEndedSignal};
    // Port-only (Redux HD): or a third side's map made from it (--match-third-side), in each game.
    std::optional<MCThirdSideMap> made;
    REQUIRE(MCTestGame::StartLogistics());
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    MakeThirdSideMap(made);
    RoomToPlanning(folder.Path(), port, made.has_value() ? std::string(ThirdSideMapName) : map, ann);

    IntoTheBattle();
    MCTelemetry::Frame(ReportedPlayMilliseconds);

    // Port-only (Redux HD): the Starbase's hold in place of the minute's battle.
    if (HoldLimit().has_value())
    {
        Hold(folder.Path());
    }
    else
    {
        HostBattle(folder.Path());
    }

    const std::string places = Leave();
    CheckNetworkReported(reports, true);
    CHECK(ann.Passed(MCTest::Option(MapOption).has_value()));
    CHECK_EQ(Heard(folder.Path() / GuestPlacesFile), places);
}

/// <summary>
/// A match's ways out between two running games, each game's steps once and in order, its battle gone and its room or its
/// games list up: REMATCH on both.
/// </summary>
TEST_CASE_ISOLATED("game: a match between two games ends, REMATCH on both back in the room")
{
    PlayEnding(MCEnding::Rematch, "29751");
}

/// <summary>The host quits the game on its results: the guest's stay up, and DONE goes to its games.</summary>
TEST_CASE_ISOLATED("game: a match between two games ends, its host quitting on the results")
{
    PlayEnding(MCEnding::HostQuits, "29753");
}

/// <summary>The host's DONE on its results, then the guest's REMATCH: the room handed to the guest.</summary>
TEST_CASE_ISOLATED("game: a match between two games ends, its host's DONE handing the room to the guest's REMATCH")
{
    PlayEnding(MCEnding::HostDone, "29755");
}

/// <summary>The guest quits the game on its results: the host's stay up, and DONE goes to its games.</summary>
TEST_CASE_ISOLATED("game: a match between two games ends, its guest quitting on the results")
{
    PlayEnding(MCEnding::GuestQuits, "29757");
}

/// <summary>The host's game drops on the results without a word: the guest's stay up, and DONE goes to its games.</summary>
TEST_CASE_ISOLATED("game: a match between two games ends, its host's game dropping on the results")
{
    PlayEnding(MCEnding::HostDrops, "29759");
}

/// <summary>The host's game drops in the battle: the guest's match ends, its results up, and DONE goes to its games.</summary>
TEST_CASE_ISOLATED("game: a match between two games ends, its host's game dropping in the battle")
{
    PlayEnding(MCEnding::HostDropsInBattle, "29761");
}

/// <summary>The guest leaves the battle by ABORT: both games' results, and DONE to each one's games.</summary>
TEST_CASE_ISOLATED("game: a match between two games ends, its guest's ABORT in the battle")
{
    PlayEnding(MCEnding::GuestAborts, "29763");
}

/// <summary>
/// Port-only (Redux HD): what's said in a match's room is in its planning, in its battle's chat, and in its room again,
/// for the player who hosts and the one who joins, however the room is kept or hosted again for the next match; another
/// room starts with none of it. A line half typed goes to nobody: the box is empty once its match has started, its TEAM
/// off. Red before: the battle's chat started empty, and so did the room after it, the half line still in its box.
/// The host's game standing still in the battle for longer than three seconds, the guest's chat alone says it's waiting.
/// </summary>
TEST_CASE_ISOLATED("game: what's said in a match's room is in its planning, its battle and its room again, and in no "
                   "other room")
{
    if (MCTestGame::Available())
    {
        PlayTalk("29504");
    }
}

namespace
{
    // ---- Three games: the host's leaves its room, a planning, a battle, a rematch's room, and the others go on ----

    /// <summary>Whether a player's game, by its name, has ended.</summary>
    using MCGameEnded = std::function<bool(std::string_view)>;

    constexpr std::string_view ThirdName = "CAT";
    constexpr size_t ThreePlayers = 3;
    constexpr std::string_view RoomLeftPort = "29840";
    constexpr std::string_view BattleLeftPort = "29842";
    constexpr std::string_view EndHeardLatePort = "28760";
    constexpr std::string_view RoomKeptPort = "28786";

    /// <summary>BOB's word that ANN is in its room, for CAT to come after her: the next host is the first to join.</summary>
    constexpr std::string_view AnnInRoomSignal = "ann-in-room";
    /// <summary>The host's room as it reads (<see cref="MatchAsPicked"/>).</summary>
    constexpr std::string_view PickedFile = "picked";
    /// <summary>A game's words of its own (<see cref="WordOf"/>): it has seen what the step is about; its part is done.</summary>
    constexpr std::string_view SeesRoomWord = "sees-room";
    constexpr std::string_view RoomTakenWord = "room-taken";
    constexpr std::string_view PlanningWord = "planning";
    constexpr std::string_view InBattleWord = "in-battle";
    constexpr std::string_view StandsStillWord = "stands-still";
    constexpr std::string_view HeardWord = "heard";
    constexpr std::string_view StandsWord = "stands";
    constexpr std::string_view UnitsWord = "units";
    constexpr std::string_view UnitsSeenWord = "units-seen";
    constexpr std::string_view PlacesWord = "places";
    constexpr std::string_view RoomAgainWord = "room-again";
    constexpr std::string_view DoneWord = "done";
    /// <summary>The teams' points the host of three sets, neither the map's own.</summary>
    constexpr std::string_view ThreePoints1 = "250,000";
    constexpr std::string_view ThreePoints2 = "350,000";
    /// <summary>The match option the host of three picks (ARTILLERY off), which no other game has as its own.</summary>
    constexpr uint32_t ThreeRule = MCMatchRule::NoArtillery;

    /// <summary>The file with <paramref name="name"/>'s game's <paramref name="word"/>.</summary>
    std::filesystem::path WordOf(const std::filesystem::path& folder, std::string_view word, std::string_view name)
    {
        return folder / std::format("{}-{}", word, name);
    }

    /// <summary>
    /// Waits for <paramref name="name"/>'s game's <paramref name="word"/>, unless <paramref name="ended"/> says that game is
    /// gone: its file.
    /// </summary>
    std::filesystem::path WaitForWord(
        const std::filesystem::path& folder, std::string_view word, std::string_view name,
        const MCGameEnded& ended = [](std::string_view) { return false; })
    {
        const std::filesystem::path said = WordOf(folder, word, name);
        PlayTo(std::format("{}'s {}", name, word), [&] { return std::filesystem::exists(said) || ended(name); });
        REQUIRE(std::filesystem::exists(said));
        return said;
    }

    /// <summary>What this game's room shows (MCRoomScreen::Seen); nothing while no room is up.</summary>
    MCRoomScreen::MCSeen RoomSeen()
    {
        const MCGuiHandle<MCRoomScreen> screen = MCTestGuest::InRoom() ? RoomScreen() : MCGuiHandle<MCRoomScreen>();
        return screen ? screen->Seen() : MCRoomScreen::MCSeen{};
    }

    /// <summary>The match as this game's room shows it: the map, each team's points and tech base.</summary>
    std::string MatchAsPicked()
    {
        const MCRoomScreen::MCSeen seen = RoomSeen();
        return std::format("{} | {} {} | {} {}", seen.Map, seen.Points1, seen.Tech1, seen.Points2, seen.Tech2);
    }

    /// <summary>Whether this game's room has <paramref name="name"/>, its host, in a team's place, and says so.</summary>
    bool RoomHostedBy(std::string_view name)
    {
        const MCRoomScreen::MCSeen seen = RoomSeen();
        const std::string host = std::format("{} (host)", name);
        return std::ranges::contains(seen.Team1, host) || std::ranges::contains(seen.Team2, host);
    }

    /// <summary>
    /// LAN's BACK and MULTIPLAYER's, by Escape: the main menu, the multiplayer game gone, as a player leaves it for the
    /// campaign.
    /// </summary>
    void LanToMainMenu()
    {
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        PlayTo("MULTIPLAYER", MCTestGuest::OnAccess);
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        PlayTo("the main menu", MCTestGuest::OnMainMenu);
        CHECK(MultiPlayer() == nullptr);
    }

    /// <summary>
    /// A new campaign begun from the main menu, what it gives its player, and the main menu again: the same whatever the
    /// game played before it.
    /// </summary>
    std::string NewCampaignGives()
    {
        MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Original);
        PlayTo("the campaign's briefing", [] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); });
        const MCLogistics& logistics = *GlobalLog();
        std::string gives = std::format(
            "mission {}, {} points, {} tons to drop, difficulty {}, {} 'Mechs and {} vehicles, {} MechWarriors, {} "
            "'Mechs and {} vehicles for sale",
            logistics.CurrentMission, ResourcePoints, MaxDeployTonnage, GameDifficulty,
            logistics.MechList->Mechs.size(), logistics.VehicleList->Vehicles.size(),
            logistics.WarriorList->Warriors.size(), logistics.PurMechList->Mechs.size(),
            logistics.PurVehicleList->Vehicles.size());
        MCMenuScreens::LeaveCampaign();
        PlayTo("the main menu", MCTestGuest::OnMainMenu);
        std::cout << std::format("  a new campaign: {}\n", gives);
        return gives;
    }

    /// <summary>
    /// The host's room for three at <paramref name="port"/>, ANN's game in it and then CAT's, each player in its place
    /// (<paramref name="places"/>) and the match picked, with points of the host's own, and told (<see cref="PickedFile"/>).
    /// </summary>
    void OpenRoomForThree(const std::filesystem::path& folder, std::string_view port,
                          std::span<const MCPlaceInRoom> places, const MCGameEnded& ended)
    {
        OpenRoom(folder, port, static_cast<int32_t>(ThreePlayers));
        WaitForGuest(GuestName, [&ended] { return ended(GuestName); });
        Say(folder / AnnInRoomSignal, "1");
        WaitForGuest(ThirdName, [&ended] { return ended(ThirdName); });
        PutInPlaces(places);
        // Picked as MATCH OPTIONS picks it: this host's own, over which the map's come.
        MultiPlayer()->OwnOptions.Rules = MultiPlayer()->WantedRules() | ThreeRule;
        GlobalLog()->Room.ChooseMission(DefaultMap);
        WaitForDataCheck();
        MCRoomScreen::TypePoints(MCRoomModel::Team1, ThreePoints1);
        MCRoomScreen::TypePoints(MCRoomModel::Team2, ThreePoints2);
        PlayTo("its points in the room",
               [] { return RoomSeen().Points1 == ThreePoints1 && RoomSeen().Points2 == ThreePoints2; });
        const std::string picked = MatchAsPicked();
        std::cout << std::format("  the match as BOB picked it: {}\n", picked);
        Say(folder / PickedFile, picked);
    }

    /// <summary>A guest's way into the room of three, as <paramref name="name"/>: CAT after ANN.</summary>
    void JoinRoomOfThree(const std::filesystem::path& folder, std::string_view port, std::string_view name)
    {
        if (name == ThirdName)
        {
            PlayTo("ANN in the room", [&folder] { return std::filesystem::exists(folder / AnnInRoomSignal); });
        }

        JoinToPlanning(folder, port, name);
    }

    /// <summary>A guest's results and DONE: the LAN games, then the main menu.</summary>
    void ResultsToMainMenu()
    {
        DoneToTheGames(ResultsUp());
        LanToMainMenu();
    }

    /// <summary>The 'Mechs <paramref name="player"/>'s player commands, a lost teammate's among them.</summary>
    std::vector<std::shared_ptr<MCMover>> CommandedBy(std::string_view player)
    {
        const std::shared_ptr<MCFidpPlayer> session = MCTestGuest::PlayerNamed(player);
        REQUIRE(session != nullptr);
        std::vector<std::shared_ptr<MCMover>> units;

        for (const auto& slot : MultiPlayer()->PlayerMoverRoster[static_cast<size_t>(session->PlayerNumber)])
        {
            if (const std::shared_ptr<MCMover> unit = LockObject(slot); unit != nullptr)
            {
                units.push_back(unit);
            }
        }

        return units;
    }

    /// <summary>
    /// That the two games left play one battle, which the new host's runs: the other's player sends every 'Mech it
    /// commands ahead and stops them; each has gone more than a tile in both games, and every unit stands in the same
    /// place. (Standing alone they'd agree with no word between the games.)
    /// </summary>
    void PlayOneBattle(const std::filesystem::path& folder, std::string_view name, std::string_view other)
    {
        const bool sends = MultiPlayer()->IsServer == 0;
        const std::vector<std::shared_ptr<MCMover>> sent = CommandedBy(sends ? name : other);
        REQUIRE(!sent.empty());
        std::vector<MCVector3D> before;
        std::ranges::transform(sent, std::back_inserter(before), &MCMover::GetPosition);
        // Sent once both games have noted where they stand.
        Say(WordOf(folder, StandsWord, name), "1");
        WaitForWord(folder, StandsWord, other);

        if (sends)
        {
            const std::vector<MCUnit> units = Units();
            const auto enemy =
                std::ranges::find_if(units, [&sent](const MCUnit& unit)
                                     { return GetMoverFromPartId(unit.PartId)->GetTeam() != sent.front()->GetTeam(); });
            REQUIRE(enemy != units.end());
            Order(sent, GoTo(enemy->At));
        }

        PlayToSecond(Scenario()->RunningTime + AdvanceSeconds);
        CHECK(!Over());

        if (sends)
        {
            Order(sent, Stop());
        }

        PlayToSecond(Scenario()->RunningTime + StandingSeconds);
        CHECK(!Over());

        for (size_t i = 0; i < sent.size(); ++i)
        {
            const float gone = (sent[i]->GetPosition() - before[i]).Magnitude();
            std::cout << std::format("  unit {} has gone {:.0f}\n", sent[i]->PartId, gone);
            CHECK(gone > MCTerrain::MetersPerVertex);
        }

        SayUnits(WordOf(folder, UnitsWord, name), Units());
        CompareUnits(WaitForWord(folder, UnitsWord, other), Units());
        Say(WordOf(folder, UnitsSeenWord, name), "1");
        WaitForWord(folder, UnitsSeenWord, other);
    }

    /// <summary>
    /// CAT's part in BOB's room and ANN's after him: BOB gone, its own screen names ANN the host, everything as BOB
    /// picked it.
    /// </summary>
    void CheckRoomTakenOver(std::string_view picked, const MCRoomScreen::MCSeen& before)
    {
        // BOB's place open again, the others' where he put them.
        std::vector<std::string> team1 = before.Team1;
        std::vector<std::string> team2 = before.Team2;
        team1.at(0) = "Open";
        team2.at(0) = std::format("{} (host)", GuestName);
        MCRoomScreen::MCSeen seen;
        // (Shown by its new host, twice: its map comes a moment after the rest.)
        PlayTo("ANN's room, everything in it as BOB picked it",
               [&]
               {
                   seen = RoomSeen();
                   return MCTestGuest::PlayerNamed(HostName) == nullptr && seen.Team1 == team1 && seen.Team2 == team2 &&
                          seen.Pool.empty() && seen.MapPicture == before.MapPicture && MatchAsPicked() == picked;
               });
        CHECK(std::ranges::any_of(seen.Chat, [](std::string_view line)
                                  { return line.contains(std::format("{} has left the game", HostName)); }));
    }

    /// <summary>
    /// ANN's part: BOB's room hers once he leaves, BOB back in it as her guest and put on her team, against CAT; her
    /// planning begun, then left by its EXIT once the others are in it.
    /// </summary>
    void TakeRoomAndLeaveItsPlanning(const std::filesystem::path& folder, std::string_view picked)
    {
        PlayTo("the room this game's", [] { return MultiPlayer()->IsHost != 0 && RoomSeen().Hosting; });
        CHECK(RoomHostedBy(GuestName));
        // (Its map asked of everyone again, the new host's to send now.)
        PlayTo("the match as BOB picked it", [picked] { return MatchAsPicked() == picked; });
        WaitForGuest(ThirdName);
        Say(WordOf(folder, RoomTakenWord, GuestName), "1");
        WaitForGuest(HostName);
        constexpr auto Places =
            std::to_array<MCPlaceInRoom>({{.Name = HostName, .Team = MCRoomModel::Team2, .Slot = 1}});
        PutInPlaces(Places);
        WaitForDataCheck();
        CHECK_EQ(MatchAsPicked(), std::string(picked));
        WaitForWord(folder, SeesRoomWord, HostName);
        BeginPlanning();
        PlayTo("the match's briefing", [] { return MCCampaignMenu::Shown(); });
        WaitForWord(folder, PlanningWord, HostName);
        WaitForWord(folder, PlanningWord, ThirdName);

        MCMenuScreens::ExitToGames();
        PlayTo("the LAN games", MCTestGuest::OnLan);
        LanToMainMenu();
    }

    /// <summary>
    /// BOB's and CAT's part once ANN has left the planning: CAT its host now, each one's BEGIN MISSION and the battle on
    /// both, with the same units; CAT ends it, and both go back to the main menu.
    /// </summary>
    void PlayWithoutPlanningsHost(const std::filesystem::path& folder, std::string_view name)
    {
        PlayTo("the match's briefing", [] { return MCCampaignMenu::Shown(); });
        Say(WordOf(folder, PlanningWord, name), "1");
        PlayTo("ANN gone", [] { return MCTestGuest::PlayerNamed(GuestName) == nullptr; });
        const bool hosts = name == ThirdName;
        PlayTo("CAT the host", [hosts] { return (MultiPlayer()->IsHost != 0) == hosts; });
        CHECK(MCCampaignMenu::Shown());

        // BOB's match option, through ANN's room and her planning: CAT's now, for the room her match goes back to.
        if (hosts)
        {
            CHECK((MultiPlayer()->MatchOptions.Rules.value_or(0) & ThreeRule) != 0);
        }

        CHECK((MultiPlayer()->Played.Rules.value_or(0) & ThreeRule) != 0);
        IntoTheBattle();
        CHECK_EQ(Side(true).size(), MechsFielded());
        CHECK_EQ(Side(false).size(), MechsFielded());
        const std::string_view other = hosts ? HostName : ThirdName;
        SayUnits(WordOf(folder, InBattleWord, name), Units());
        CompareUnits(WaitForWord(folder, InBattleWord, other), Units());
        PlayOneBattle(folder, name, other);

        if (hosts)
        {
            ScenarioResult = BothSidesLost;
            MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
        }

        ResultsToMainMenu();
    }

    /// <summary>A guest's part of the first three-game test, as <paramref name="name"/>.</summary>
    void LeaveRoomAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        // Whoever hosts the planning at its end gives the battle its BETTER PATHFINDING.
        GBetterPathfinding = HostsBetterPathfinding ? 1 : 0;
        REQUIRE(MCTestGame::StartLogistics());
        JoinRoomOfThree(folder, RoomLeftPort, name);
        PlayTo("BOB's picks", [&folder] { return std::filesystem::exists(folder / PickedFile); });
        const std::string picked = Heard(folder / PickedFile);
        PlayTo("the room as BOB picked it",
               [&picked] { return MatchAsPicked() == picked && RoomSeen().Pool.empty() && RoomHostedBy(HostName); });
        const MCRoomScreen::MCSeen before = RoomSeen();
        CHECK(!before.Hosting);
        Say(WordOf(folder, SeesRoomWord, name), "1");

        if (name == GuestName)
        {
            TakeRoomAndLeaveItsPlanning(folder, picked);
        }
        else
        {
            CheckRoomTakenOver(picked, before);
            Say(WordOf(folder, RoomTakenWord, name), "1");
            PlayWithoutPlanningsHost(folder, name);
        }

        Say(WordOf(folder, DoneWord, name), "1");
    }

    /// <summary>
    /// BOB's part of the first three-game test: his room of three left by LEAVE, then joined from the LAN games as
    /// ANN's guest: none of a host's controls left, and the battle after hers.
    /// </summary>
    void LeaveRoomAsHost(const std::filesystem::path& folder, const MCGameEnded& ended)
    {
        constexpr auto Places = std::to_array<MCPlaceInRoom>(
            {{.Name = HostName}, {.Name = ThirdName, .Slot = 1}, {.Name = GuestName, .Team = MCRoomModel::Team2}});
        REQUIRE(MCTestGame::StartLogistics());
        OpenRoomForThree(folder, RoomLeftPort, Places, ended);
        const auto wait = [&folder, &ended](std::string_view word, std::string_view name)
        { WaitForWord(folder, word, name, ended); };
        wait(SeesRoomWord, GuestName);
        wait(SeesRoomWord, ThirdName);

        MCRoomEnd::Leave();
        PlayTo("the LAN games", MCTestGuest::OnLan);
        wait(RoomTakenWord, GuestName);
        wait(RoomTakenWord, ThirdName);

        // By LAN's search, as its list's: a game that has taken a room over may take joins on a port of its own.
        MultiPlayer()->SessionManager->ConnectTcp(std::format(":{}", RoomLeftPort));
        MCGamesScreen& lan = *MCTestGuest::Games(MCGamesWhere::Lan);
        lan.SetPlayerName(std::string(HostName));
        PlayTo("ANN's room on the list", [&lan] { return !lan.Seen().Rows.empty(); });
        MCTestGuest::JoinLanRow(lan, 0);
        PlayTo("ANN's room", [] { return RoomHostedBy(GuestName); });
        const MCRoomScreen::MCSeen seen = RoomSeen();
        CHECK(!seen.Hosting);
        CHECK(seen.Start.empty());
        CHECK(!seen.CanBegin);
        CHECK_EQ(MultiPlayer()->IsHost, 0);
        CHECK_EQ(MultiPlayer()->IsServer, 0);
        Say(WordOf(folder, SeesRoomWord, HostName), "1");
        PlayWithoutPlanningsHost(folder, HostName);
        wait(DoneWord, GuestName);
        wait(DoneWord, ThirdName);
    }

    /// <summary>
    /// What BOB said in the battle as a guest's game has it, his line to all come (the last he said): the one to his team
    /// before it, once and as the team's, in his <paramref name="teammate"/>'s game, and not in the other team's.
    /// </summary>
    void CheckHeardInBattle(bool teammate)
    {
        PlayTo("BOB's line to all", [] { return std::ranges::contains(Talk(), BattleLine); });
        const std::vector<std::string> heard = teammate
                                                   ? std::vector{std::string(BattleTeamLine), std::string(BattleLine)}
                                                   : std::vector{std::string(BattleLine)};
        CHECK_EQ(Talk(), heard);
        const std::vector<MCChatView::MCLine> lines = MCChatView::Read(MultiPlayer()->Chat);
        const auto toTeam = std::ranges::find(lines, BattleTeamLine, &MCChatView::MCLine::Text);
        CHECK_EQ(toTeam != lines.end() && toTeam->Team, teammate);
    }

    /// <summary>
    /// A guest's part of the second three-game test, as <paramref name="name"/>: BOB's game gone in the battle, ANN's runs
    /// it on with BOB's 'Mechs CAT's to command; the same results on both, and REMATCH on both back in one room, ANN's;
    /// she leaves it and it's CAT's; then a new campaign, the same as before any of it.
    /// </summary>
    void LoseHostInBattleAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        const bool hosts = name == GuestName;
        const std::string_view other = hosts ? ThirdName : GuestName;
        const auto wait = [&folder, other](std::string_view word) { return WaitForWord(folder, word, other); };

        // Once ANN runs the battle its BETTER PATHFINDING is hers.
        GBetterPathfinding = HostsBetterPathfinding ? 1 : 0;
        REQUIRE(MCTestGame::StartLogistics());
        const std::string gives = NewCampaignGives();
        JoinRoomOfThree(folder, BattleLeftPort, name);
        IntoTheBattle();
        Say(WordOf(folder, InBattleWord, name), "1");
        CheckHeardInBattle(name == ThirdName);
        Say(WordOf(folder, HeardWord, name), "1");
        PlayTo("BOB's game gone", [] { return MCTestGuest::PlayerNamed(HostName) == nullptr; });
        PlayTo("ANN's battle",
               [hosts]
               {
                   const std::shared_ptr<MCFidpPlayer> ann = MCTestGuest::PlayerNamed(GuestName);
                   return ann != nullptr && MultiPlayer()->ServerID == ann->Id &&
                          (MultiPlayer()->IsServer != 0) == hosts;
               });
        CHECK_EQ(MultiPlayer()->IsHost != 0, hosts);

        // BOB's 'Mechs are CAT's after her own, in both games' rosters.
        PlayTo("BOB's 'Mechs CAT's", [] { return CommandedBy(ThirdName).size() == 2 * MechsFielded(); });
        PlayOneBattle(folder, name, other);

        if (hosts)
        {
            ScenarioResult = BothSidesLost;
            MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
        }

        // The same results on both, before REMATCH is asked for: a red one says which it was.
        MCResultsScreen& results = ResultsUp();
        const std::string places = PlacesOf(results);
        Say(WordOf(folder, PlacesWord, name), places);
        CHECK_EQ(Heard(wait(PlacesWord)), places);

        RematchToTheRoom(results);
        const std::string picked = Heard(folder / PickedFile);
        PlayTo("both in ANN's room, the match as BOB picked it",
               [&picked]
               {
                   return RoomHostedBy(GuestName) && std::ranges::contains(RoomSeen().Team1, ThirdName) &&
                          MatchAsPicked() == picked;
               });
        Say(WordOf(folder, RoomAgainWord, name), "1");
        wait(RoomAgainWord);

        if (!hosts)
        {
            PlayTo("the room CAT's, the match as it was",
                   [&picked] { return RoomHostedBy(ThirdName) && RoomSeen().Hosting && MatchAsPicked() == picked; });
            CHECK(MultiPlayer()->IsHost != 0);
        }

        MCRoomEnd::Leave();
        PlayTo("the LAN games", MCTestGuest::OnLan);
        LanToMainMenu();
        CHECK_EQ(NewCampaignGives(), gives);
        Say(WordOf(folder, DoneWord, name), "1");
    }

    /// <summary>BOB's part of the second three-game test: his match of three into its battle, and his game gone.</summary>
    void LoseHostInBattleAsHost(const std::filesystem::path& folder, const MCGameEnded& ended)
    {
        constexpr auto Places = std::to_array<MCPlaceInRoom>(
            {{.Name = HostName}, {.Name = ThirdName, .Slot = 1}, {.Name = GuestName, .Team = MCRoomModel::Team2}});
        REQUIRE(MCTestGame::StartLogistics());
        OpenRoomForThree(folder, BattleLeftPort, Places, ended);
        BeginPlanning();
        IntoTheBattle();

        WaitForWord(folder, InBattleWord, GuestName, ended);
        WaitForWord(folder, InBattleWord, ThirdName, ended);

        // A line to BOB's team, CAT, and one to all, each from his battle's chat box.
        for (const auto& [line, toTeam] : {std::pair{BattleTeamLine, true}, std::pair{BattleLine, false}})
        {
            MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
            PlayFrame();
            SayInOpenBox(line, toTeam);
        }

        WaitForWord(folder, HeardWord, GuestName, ended);
        WaitForWord(folder, HeardWord, ThirdName, ended);
        PlayToSecond(ScenarioTime + EndingBattleSeconds);
        DropLinks();
        Say(folder / HostActedSignal, "1");

        // Each step's word waited for in turn: they take longer together than one wait lasts.
        for (const std::string_view word : {UnitsWord, PlacesWord, RoomAgainWord, DoneWord})
        {
            for (const std::string_view name : {GuestName, ThirdName})
            {
                CHECK(WordFromGone(WordOf(folder, word, name), [&] { return ended(name); }));
            }
        }
    }

    /// <summary>
    /// A guest's part of the third three-game test: ANN's game stands still as BOB ends the match and goes. The same
    /// results on both guests'.
    /// </summary>
    void HearEndLateAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        constexpr std::chrono::seconds StandsStill{5};
        REQUIRE(MCTestGame::StartLogistics());
        JoinRoomOfThree(folder, EndHeardLatePort, name);
        IntoTheBattle();
        Say(WordOf(folder, InBattleWord, name), "1");

        if (name == GuestName)
        {
            PlayTo("CAT's battle",
                   [&folder] { return std::filesystem::exists(WordOf(folder, InBattleWord, ThirdName)); });
            PlayToSecond(ScenarioTime + EndingBattleSeconds);
            const auto until = std::chrono::steady_clock::now() + StandsStill;
            Say(WordOf(folder, StandsStillWord, name), "1");
            CHECK(WordFromGone(folder / HostActedSignal));
            std::this_thread::sleep_until(until);
        }

        const std::string places = PlacesOf(ResultsUp());
        CHECK_EQ(ScenarioResult, BothSidesLost);
        Say(WordOf(folder, PlacesWord, name), places);
        CHECK_EQ(Heard(WaitForWord(folder, PlacesWord, name == GuestName ? ThirdName : GuestName)), places);
        Say(WordOf(folder, DoneWord, name), "1");
    }

    /// <summary>BOB's part of the third three-game test: the match ended, and his game gone from its results.</summary>
    void HearEndLateAsHost(const std::filesystem::path& folder, const MCGameEnded& ended)
    {
        constexpr auto Places = std::to_array<MCPlaceInRoom>(
            {{.Name = HostName}, {.Name = ThirdName, .Slot = 1}, {.Name = GuestName, .Team = MCRoomModel::Team2}});
        REQUIRE(MCTestGame::StartLogistics());
        OpenRoomForThree(folder, EndHeardLatePort, Places, ended);
        BeginPlanning();
        IntoTheBattle();
        WaitForWord(folder, StandsStillWord, GuestName, ended);
        ScenarioResult = BothSidesLost;
        MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
        ResultsUp();
        DropLinks();
        Say(folder / HostActedSignal, "1");

        for (const std::string_view name : {GuestName, ThirdName})
        {
            CHECK(WordFromGone(WordOf(folder, DoneWord, name), [&] { return ended(name); }));
        }
    }

    /// <summary>
    /// The whole of this game's room: its players' numbers, each team's slots and its group's players, and the match as
    /// picked, its rules too.
    /// </summary>
    std::string RoomWhole()
    {
        const MCMultiPlayer& game = *MultiPlayer();
        MCSessionManager& manager = *game.SessionManager;

        if (GlobalLog() == nullptr || !GlobalLog()->Room.Made())
        {
            return "no room";
        }

        const auto numbers = [](const auto& ids)
        {
            std::string said;

            for (const uint32_t id : ids)
            {
                said += std::format(" {:x}", id);
            }

            return said;
        };

        const auto group = [&](uint32_t id)
        {
            const std::shared_ptr<MCFidpGroup> team = manager.GetGroup(id);
            return team != nullptr ? numbers(std::set(team->Players.begin(), team->Players.end())) : " none";
        };

        std::set<uint32_t> players;
        std::ranges::transform(manager.GetPlayers(nullptr), std::inserter(players, players.end()),
                               [](const std::shared_ptr<MCFidpPlayer>& player) { return player->Id; });
        const MCRoomModel& room = GlobalLog()->Room;
        return std::format("players{}, slots{} against{}, teams{} against{}, {}, rules {:x}", numbers(players),
                           numbers(room.Team1Players), numbers(room.Team2Players), group(game.InnerSphereGroupID),
                           group(game.ClanGroupID), MatchAsPicked(), game.Played.Rules.value_or(0));
    }

    /// <summary>
    /// One of the three's part (<paramref name="name"/>) in three matches of one room that every game keeps, from the room
    /// on: each match over, everyone's REMATCH, BOB's first or last, is the same room (<see cref="RoomWhole"/>) in every
    /// game. In the second CAT is on ANN's team, moved there on BOB's screen: the drop's weight shared as the room has the
    /// teams, and the same units in every battle.
    /// </summary>
    void PlayInKeptRoom(const std::filesystem::path& folder, std::string_view name, const MCGameEnded& ended)
    {
        constexpr int32_t Matches = 3;
        const bool hosts = name == HostName;
        const std::shared_ptr<MCFidpSession> session = MultiPlayer()->SessionManager->CurrentSession();
        int32_t match = 0;
        const auto numbered = [&match](std::string_view word) { return std::format("{}-{}", word, match); };
        const auto say = [&](std::string_view word, std::string_view text = "1")
        { Say(WordOf(folder, numbered(word), name), text); };
        const auto wait = [&](std::string_view word, std::string_view other)
        { return WaitForWord(folder, numbered(word), other, ended); };
        const auto everyone = [&](std::string_view word)
        {
            say(word);

            for (const std::string_view other : {HostName, GuestName, ThirdName})
            {
                wait(word, other);
            }
        };

        for (; match < Matches; ++match)
        {
            // CAT on BOB's team in the first match, on ANN's from the second on.
            const std::string_view alone = match == 0 ? GuestName : HostName;

            if (hosts)
            {
                WaitForDataCheck();
                say(SeesRoomWord, RoomWhole());
            }

            const std::string room = Heard(wait(SeesRoomWord, HostName));
            std::cout << std::format("  match {}: {}\n", match + 1, room);
            PlayTo("the room as BOB has it", [&room] { return RoomWhole() == room; });
            everyone(RoomTakenWord);

            if (hosts)
            {
                BeginPlanning();
            }

            PlayTo("the match's briefing", [] { return MCCampaignMenu::Shown(); });
            say(PlanningWord, std::format("{}", MaxDeployTonnage));
            const std::string whole = Heard(wait(PlanningWord, alone));
            CHECK_EQ(name == alone ? MaxDeployTonnage : 2 * MaxDeployTonnage, std::stoi(whole));
            IntoTheBattle();
            SayUnits(WordOf(folder, numbered(InBattleWord), name), Units());

            for (const std::string_view other : {HostName, GuestName, ThirdName})
            {
                CompareUnits(wait(InBattleWord, other), Units());
            }

            everyone(HeardWord);

            if (hosts)
            {
                ScenarioResult = BothSidesLost;
                MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
            }

            MCResultsScreen& results = ResultsUp();
            CHECK(MCRoomEnd::InNextSession());
            everyone(PlacesWord);
            const bool hostFirst = match != 1;

            if (hosts != hostFirst)
            {
                wait(RoomAgainWord, hostFirst ? HostName : GuestName);
                wait(RoomAgainWord, hostFirst ? HostName : ThirdName);
            }

            RematchToTheRoom(results);
            say(RoomAgainWord);
            PlayTo("everyone in the room as they were", [&room] { return RoomWhole() == room; });
            CHECK(!MCRoomEnd::AnyOnResults());
            CHECK(MultiPlayer()->SessionManager->CurrentSession() == session);
            everyone(DoneWord);

            if (hosts && match == 0)
            {
                constexpr auto Places =
                    std::to_array<MCPlaceInRoom>({{.Name = ThirdName, .Team = MCRoomModel::Team2, .Slot = 1}});
                PutInPlaces(Places);
                PlayTo("CAT on ANN's team",
                       [&room]
                       {
                           const std::string now = RoomWhole();
                           return now != room && MCTestGuest::TeamsAre({MCTestGuest::PlayerNamed(HostName)->Id},
                                                                       {MCTestGuest::PlayerNamed(GuestName)->Id,
                                                                        MCTestGuest::PlayerNamed(ThirdName)->Id});
                       });
            }
        }
    }

    /// <summary>A guest's part of the kept room's test (<see cref="PlayInKeptRoom"/>).</summary>
    void PlayInKeptRoomAsGuest(const std::filesystem::path& folder, std::string_view name)
    {
        MCSayKeepsRoomForTests(true);
        REQUIRE(MCTestGame::StartLogistics());
        JoinRoomOfThree(folder, RoomKeptPort, name);
        PlayInKeptRoom(folder, name, [](std::string_view) { return false; });
        Say(WordOf(folder, DoneWord, name), "1");
    }

    /// <summary>BOB's part of it, who hosts.</summary>
    void PlayInKeptRoomAsHost(const std::filesystem::path& folder, const MCGameEnded& ended)
    {
        constexpr auto Places = std::to_array<MCPlaceInRoom>(
            {{.Name = HostName}, {.Name = ThirdName, .Slot = 1}, {.Name = GuestName, .Team = MCRoomModel::Team2}});
        MCSayKeepsRoomForTests(true);
        REQUIRE(MCTestGame::StartLogistics());
        OpenRoomForThree(folder, RoomKeptPort, Places, ended);
        PlayInKeptRoom(folder, HostName, ended);

        for (const std::string_view name : {GuestName, ThirdName})
        {
            WaitForWord(folder, DoneWord, name, ended);
        }

        MCSayKeepsRoomForTests(false);
    }

    /// <summary>
    /// A test of three games: this one's BOB, who hosts (<paramref name="host"/>), or a guest of the name its options say
    /// (<paramref name="guest"/>), in a process of its own.
    /// </summary>
    void PlayThree(std::string_view port,
                   const std::function<void(const std::filesystem::path&, const MCGameEnded&)>& host,
                   const std::function<void(const std::filesystem::path&, std::string_view)>& guest)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::SaveGameCleanup saves;

        if (const auto shared = MCTest::Option(GuestFolderOption); shared.has_value())
        {
            const std::filesystem::path folder = MCFileSystem::FromUtf8(*shared);
            HostEnded = folder / HostEndedSignal;
            guest(folder, MCTest::Option(GuestNameOption).value_or(GuestName));
            return;
        }

        MCScratchFolder folder("mc_tests_match_three", port);
        std::map<std::string_view, std::unique_ptr<MCTestGuest::PeerProcess>> guests;

        for (const std::string_view name : {GuestName, ThirdName})
        {
            guests[name] = std::make_unique<MCTestGuest::PeerProcess>(
                name, std::vector<std::pair<std::string, std::string>>{
                          {std::string(GuestFolderOption), MCFileSystem::ToUtf8(folder.Path())},
                          {std::string(GuestNameOption), std::string(name)}});
        }

        {
            const MCHostEnd ended{folder.Path() / HostEndedSignal};
            host(folder.Path(), [&guests](std::string_view name) { return guests.at(name)->Ended(); });
        }

        for (const auto& [name, game] : guests)
        {
            CHECK(game->Passed());
        }
    }
}

/// <summary>
/// Three games: BOB's room of ANN and CAT, then the planning of ANN's, each losing its host. BOB leaves: the room is
/// ANN's on CAT's own screen, everything as BOB picked it. BOB joins it as her guest, a host a moment ago, with none of a
/// host's controls. ANN puts him on her team, begins the planning and leaves it by EXIT: CAT, next, and BOB press BEGIN
/// MISSION and the battle starts on both, the same units in it, CAT's game running BOB's too. All three end on the main
/// menu.
/// </summary>
TEST_CASE_ISOLATED("game: three games' room, then its planning, lose their hosts, and the others play the battle")
{
    PlayThree(RoomLeftPort, LeaveRoomAsHost, LeaveRoomAsGuest);
}

/// <summary>
/// Three games: what BOB says in the battle to his team reaches CAT, on it, once, and ANN, on the other, never; what he
/// says to all reaches both. BOB's drops in the battle, and ANN's runs it on, BOB's 'Mechs CAT's: sent ahead with her own they go to
/// the same places in both, and the results are the same. REMATCH on both is one room, ANN's; she leaves it and it's
/// CAT's, as it was picked. Then each one's new campaign gives what one gave before any of it.
/// </summary>
TEST_CASE_ISOLATED("game: three games' battle, then their rematch's room, lose their hosts, and a new campaign is as "
                   "ever after it")
{
    PlayThree(BattleLeftPort, LoseHostInBattleAsHost, LoseHostInBattleAsGuest);
}

/// <summary>
/// Port fix (Redux HD): three games: ANN's stands still for five seconds as BOB ends the match and leaves its results, so
/// it hears both at once: her results are CAT's. Red before: his end went unread, and her game ran the battle on alone.
/// </summary>
TEST_CASE_ISOLATED(
    "game: three games' match has one end for a guest whose game stood still as its host ended it and went")
{
    PlayThree(EndHeardLatePort, HearEndLateAsHost, HearEndLateAsGuest);
}

/// <summary>
/// Port-only (Redux HD): three games that keep their room play three matches in it, in one session: after each, everyone's
/// REMATCH, in any order, is the room as it was, each player with their number, slot, team and the match's options, and a
/// team changed in the second is changed in every game (<see cref="PlayInKeptRoom"/>). Red without the last match's state
/// gone as the room opens: a room that takes no team, map or points.
/// </summary>
TEST_CASE_ISOLATED(
    "game: three games that keep their room play three matches in one session, a team changed between them")
{
    PlayThree(RoomKeptPort, PlayInKeptRoomAsHost, PlayInKeptRoomAsGuest);
}
#define TRIAL_KEEPS_ROOM

// ---- Scratch, never merged: the kept rooms' trial's player (from live-rooms' d974696ca), appended to MatchTests.cpp ----
// Plays by orders: --room-player <folder> --room-name <player> reads order-001, order-002... from the folder and says in
// said.txt, a line each with the time (UTC): ORDER/DID/FAILED <n>; and in JSON STATE (whatever changed on its screen,
// in its session and room), PLAN (once a match, at the planning), LOOK (the order look) and RESULT (once a match).
// Says it keeps its room (KeepsRoom) in a build that can, unless --room-old. TRIAL_KEEPS_ROOM comes from make_player.sh.
#include "../MCWebSocketOpen.h"
#include "MCTestVersion.h"
#include "logistics/MCUnitLimits.h"
#include "network/MCInternetGame.h"
#include "network/MCRematch.h"
#include "network/MCRoomEnd.h"
#include <nlohmann/json.hpp>
#include <sstream>

namespace
{
    using PlayerJson = nlohmann::json;
    /// <summary>The least time a frame takes (its own: MCTwoGames' went on 24 Dec).</summary>
    constexpr std::chrono::milliseconds PlayerLeastFrame{16};
    std::ofstream PlayerSaid;
    /// <summary>The matches this game has started, and the last it said its PLAN and its RESULT of.</summary>
    int32_t PlayerMatch = 0;
    int32_t PlayerPlanned = 0;
    int32_t PlayerResulted = 0;
    /// <summary>What to do at a moment of its own (the order arm): "end crash", "results stall 5".</summary>
    std::string PlayerArmed;
    /// <summary>Where each unit stood at this game's last look, by its part.</summary>
    std::map<int32_t, MCVector3D> PlayerStood;
    /// <summary>The count's own proof (the order wrong-team): this player said on the other team, by this game alone.</summary>
    std::string PlayerWrongTeam;

    void PlayerSay(std::string_view text)
    {
        const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
        PlayerSaid << std::format("{:%H:%M:%S} {}\n", now, text) << std::flush;
    }

    MCSessionManager* PlayerSession()
    {
        MCSessionManager* manager = MultiPlayer() != nullptr ? MultiPlayer()->SessionManager.get() : nullptr;
        return manager != nullptr && manager->CurrentSession() != nullptr ? manager : nullptr;
    }

    /// <summary>
    /// The session (none out of one), by the random high word its players' numbers all share (MCDirectPlay): the same on
    /// every game in it, a change of host too, and another once the room is hosted again. A host can't say its GUID.
    /// </summary>
    PlayerJson PlayerSessionId()
    {
        MCSessionManager* manager = PlayerSession();
        return manager != nullptr ? PlayerJson(std::format("{:04x}", manager->MyPlayerID >> 16)) : PlayerJson(nullptr);
    }

    /// <summary>Player <paramref name="id"/>'s name, one who has just left too.</summary>
    std::string PlayerNameOf(uint32_t id)
    {
        static std::map<uint32_t, std::string> names;

        for (const auto& player : PlayerSession()->GetPlayers(nullptr))
        {
            if (player != nullptr)
            {
                names[player->Id] = player->Name;
            }
        }

        const auto found = names.find(id);
        return found != names.end() ? found->second : std::format("?{}", id);
    }

    /// <summary>Everyone's team and slot as <paramref name="from"/> has them (the room, or the match at START).</summary>
    PlayerJson PlayerTeams(const auto& from)
    {
        PlayerJson teams = PlayerJson::array();

        for (const int32_t team : {1, 2})
        {
            const auto& ids = team == 1 ? from.Team1Players : from.Team2Players;

            for (size_t slot = 0; slot < ids.size(); ++slot)
            {
                if (ids[slot] != MCRoomModel::NoPlayer)
                {
                    const std::string name = PlayerNameOf(ids[slot]);
                    teams.push_back({name, name == PlayerWrongTeam ? 3 - team : team, slot});
                }
            }
        }

        return teams;
    }

    PlayerJson PlayerKeeps()
    {
#ifdef TRIAL_KEEPS_ROOM
        return MCRoomEnd::KeepsRoom();
#else
        return nullptr;
#endif
    }

    bool PlayerResultsUp()
    {
        return Scenario() != nullptr && Mission() != nullptr && Mission()->State == MCMissionState::Results &&
               Mission()->ResultsUp();
    }

    std::string PlayerScreen()
    {
        if (Scenario() != nullptr && Mission() != nullptr && Mission()->State == MCMissionState::Results)
        {
            return Mission()->ResultsUp() ? "results" : "battle over";
        }

        if (MultiPlayer() != nullptr && MultiPlayer()->InMission && Scenario() != nullptr)
        {
            return Scenario()->StartingUp ? "starting" : "battle";
        }

        return GlobalLog() == nullptr         ? "between"
               : MCCampaignMenu::Shown()      ? "planning"
               : MCTestGuest::InRoom()        ? "room"
               : MCTestGuest::OnInternet()    ? "internet"
               : MCTestGuest::OnLan()         ? "lan"
               : MCScreenChange::HoldsInput() ? "changing"
                                              : "another screen";
    }

    PlayerJson PlayerState()
    {
        const std::string screen = PlayerScreen();
        PlayerJson state = {{"screen", screen}, {"match", PlayerMatch}, {"sid", PlayerSessionId()}};

        if (MCSessionManager* manager = PlayerSession(); manager != nullptr)
        {
            state["host"] = manager->IsHost != 0;
            state["server"] = MultiPlayer()->IsServer != 0;
            state["kept"] = PlayerKeeps();
            PlayerJson players = PlayerJson::array();

            for (const auto& player : manager->GetPlayers(nullptr))
            {
                if (player != nullptr)
                {
                    players.push_back({player->Name, player->Id});
                }
            }

            state["players"] = players;

            if (manager->Internet != nullptr)
            {
                state["code"] = manager->Internet->Code();
            }

            if (screen == "room")
            {
                const MCRoomModel& room = GlobalLog()->Room;
                PlayerJson away = PlayerJson::array();

                for (const MCRoomEnd::MCAway& place : MCRoomEnd::AwayPlaces())
                {
                    away.push_back({place.Name, place.Note});
                }

                state["room"] = {{"hosting", room.Hosting()},
                                 {"map", room.MissionName},
                                 {"canstart", room.CanStart},
                                 {"waits", room.StartWaits},
                                 {"teams", PlayerTeams(room)},
                                 {"points", {room.Team1Points, room.Team2Points}},
                                 {"rules", MultiPlayer()->OwnOptions.Rules.value_or(0)},
                                 {"away", away}};
            }
        }

        if (PlayerResultsUp())
        {
            const MCOptionalRef<MCResultsScreen> results = MCResultsMenu::Screen();
            state["choice"] = static_cast<int32_t>(MCRematch::Own());
            state["rematch"] = results.has_value() && results->get().RematchShown();
            state["choices"] = results.has_value() ? results->get().ChoicesText() : "";
        }

        if (screen == "internet" || screen == "lan")
        {
            state["rows"] =
                MCTestGuest::Games(screen == "lan" ? MCGamesWhere::Lan : MCGamesWhere::Internet)->Seen().Rows;
        }

        if (const std::string dialog = MCTestGuest::DialogText(); !dialog.empty())
        {
            state["dialog"] = dialog;
        }

        return state;
    }

    /// <summary>The match as this game plays it: its session, its players' teams, the points, the map and the options.</summary>
    PlayerJson PlayerMatchFacts()
    {
        const MCMultiPlayer& game = *MultiPlayer();
        return {{"match", PlayerMatch},
                {"sid", PlayerSessionId()},
                {"kept", PlayerKeeps()},
                {"teams", PlayerTeams(game.Match)},
                {"pools", {game.Match.Team1Points, game.Match.Team2Points}},
                {"map", GlobalLog() != nullptr ? GlobalLog()->Room.MissionName : ""},
                {"options",
                 {game.Played.Rules.value_or(0), static_cast<int32_t>(game.Played.Weather.value_or(MCWeatherKind{})),
                  static_cast<int32_t>(game.Played.TimeOfDay.value_or(MCTimeOfDay{}))}}};
    }

    void PlayerSaysLook()
    {
        PlayerJson look = PlayerMatchFacts();
        look["screen"] = PlayerScreen();
        look["server"] = MultiPlayer()->IsServer != 0;
        look["seconds"] = Scenario()->RunningTime;
        look["tile"] = MCTerrain::MetersPerVertex;
        PlayerJson units = PlayerJson::array();

        for (int32_t i = 0; i < MultiPlayer()->NumMovers; ++i)
        {
            const std::shared_ptr<MCMover> unit = MultiPlayer()->RosterMover(i);

            if (unit == nullptr)
            {
                continue;
            }

            float left = 0.0f;
            std::ranges::for_each(unit->Armor, [&left](const MCArmorLocation& place) { left += place.CurArmor; });
            std::ranges::for_each(unit->Body,
                                  [&left](const MCBodyLocation& place) { left += place.CurInternalStructure; });
            const MCVector3D at = unit->GetPosition();
            const auto stood = PlayerStood.find(unit->PartId);
            const float gone = stood != PlayerStood.end() ? (at - stood->second).Magnitude() : 0.0f;
            units.push_back(PlayerJson::array({static_cast<int32_t>(unit->PartId), unit->GetCommanderId(),
                                               static_cast<int32_t>(unit->GetAlignment()), at.X, at.Y,
                                               unit->IsDisabled() != 0, left, gone, IsComputerUnit(*unit)}));
            PlayerStood[unit->PartId] = at;
        }

        look["units"] = units;
        PlayerSay("LOOK " + look.dump());
    }

    /// <summary>What was armed for <paramref name="moment"/> done, once.</summary>
    void PlayerAt(std::string_view moment)
    {
        std::istringstream words(PlayerArmed);
        std::string when;
        std::string what;
        float seconds = 0.0f;
        words >> when >> what >> seconds;

        if (when != moment)
        {
            return;
        }

        PlayerArmed.clear();
        PlayerSay(std::format("ARMED {} at {}", what, moment));

        if (what == "crash")
        {
            std::_Exit(0);
        }

        // The whole game's thread stopped, as a hung one (its links' own threads go on).
        std::this_thread::sleep_for(std::chrono::duration<float>(seconds));
        PlayerSay("goes on");
    }

    /// <summary>A frame at the clock's own pace, what's armed for it done, and what changed said.</summary>
    void PlayerFrame()
    {
        constexpr auto LookEvery = std::chrono::milliseconds(100);
        static auto last = std::chrono::steady_clock::now();
        static auto looked = last;
        static std::string said;
        static bool planning = false;

        std::this_thread::sleep_until(last + PlayerLeastFrame);
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::chrono::duration<float>(now - last).count();
        last = now;
        MCTestGame::RunFrame(std::min(seconds, MCScenario::MaxFrameLength));

        if (MultiPlayer() != nullptr && MultiPlayer()->InLogistics != planning)
        {
            planning = MultiPlayer()->InLogistics;

            if (planning)
            {
                ++PlayerMatch;
                PlayerSay(std::format("START {}", PlayerMatch));
                PlayerAt("start");
            }
        }

        if (MCCampaignMenu::Shown() && PlayerPlanned != PlayerMatch && PlayerSession() != nullptr)
        {
            PlayerPlanned = PlayerMatch;
            PlayerJson plan = PlayerMatchFacts();
            plan["points"] = ResourcePoints;
            plan["tons"] = MaxDeployTonnage;
            PlayerSay("PLAN " + plan.dump());
            PlayerAt("planning");
        }

        if (Scenario() != nullptr && MultiPlayer() != nullptr && MultiPlayer()->InMission && ScenarioResult != 0)
        {
            PlayerAt("end");
        }

        if (PlayerResultsUp() && PlayerResulted != PlayerMatch)
        {
            PlayerResulted = PlayerMatch;
            PlayerJson places = PlayerJson::array();

            for (const MCResultsScreen::MCPlaceRow& place : MCResultsMenu::Screen()->get().Places())
            {
                places.push_back({place.At, place.Name, place.Kills, place.Side});
            }

            PlayerSay("RESULT " +
                      PlayerJson{{"match", PlayerMatch}, {"result", ScenarioResult}, {"places", places}}.dump());
            PlayerAt("results");
        }

        if (now - looked >= LookEvery)
        {
            looked = now;

            if (std::string state = PlayerState().dump(); state != said)
            {
                PlayerSay("STATE " + state);
                said = std::move(state);
            }
        }
    }

    void PlayerPlayTo(std::string_view what, const std::function<bool()>& done)
    {
        // A slow machine's load, and the longest wait of the trial's faults, are inside it.
        constexpr std::chrono::seconds Longest{180};
        const auto from = std::chrono::steady_clock::now();

        while (!done())
        {
            if (std::chrono::steady_clock::now() - from > Longest)
            {
                FAIL(std::format("waited for {}", what));
            }

            PlayerFrame();
        }
    }

    std::shared_ptr<MCFidpPlayer> PlayerCalled(const std::string& name)
    {
        std::shared_ptr<MCFidpPlayer> player = MCTestGuest::PlayerNamed(name);
        REQUIRE(player != nullptr);
        return player;
    }

    /// <summary>INTERNET, or the LAN games at <paramref name="address"/>, with this player's name on it.</summary>
    MCGamesScreen& PlayerGames(bool internet, const std::string& address, const std::string& name)
    {
        if (!(internet ? MCTestGuest::OnInternet() : MCTestGuest::OnLan()))
        {
            MCMainMenuModel::SetNetworkForTests(true);
            MCMainMenuScreens::ShowNow(MCMainPanel::Multiplayer);
            PlayerPlayTo("MULTIPLAYER", MCTestGuest::OnAccess);
            internet ? MCTestGuest::PressInternet() : MCTestGuest::PressLan();
            PlayerPlayTo("the games", internet ? MCTestGuest::OnInternet : MCTestGuest::OnLan);
            MCMainMenuModel::SetNetworkForTests(std::nullopt);
        }

        if (!internet)
        {
            MultiPlayer()->SessionManager->ConnectTcp(address);
        }

        MCGamesScreen& games = *MCTestGuest::Games(internet ? MCGamesWhere::Internet : MCGamesWhere::Lan);
        games.SetPlayerName(name);
        return games;
    }

    /// <summary>From the planning to the battle: the 'Mechs bought and dropped, BEGIN MISSION, the load.</summary>
    void PlayerDeploys()
    {
        PlayerPlayTo("the planning", [] { return MCCampaignMenu::Shown() && PlayerPlanned == PlayerMatch; });
        MCCampaignScreen& screen = MCRemadeTest::CampaignScreen(MCCampaignScreen::MCTab::Briefing);

        if (MCDeploy::ReadyUnits().empty())
        {
            MCRemadeTest::FieldMechs(screen, MechsFielded());
        }

        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        PlayerFrame();

        for (const std::shared_ptr<MCLogPart>& unit : MCDeploy::ReadyUnits())
        {
            if (MCDeploy::CantDrop(*unit) == MCDeploy::MCRefusal::None)
            {
                CHECK(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
                CHECK(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
            }
        }

        PlayerFrame();
        REQUIRE(MCDeploy::CanBegin());
        screen.PressBegin();
        PlayerPlayTo(
            "the battle",
            [] { return MultiPlayer()->InMission && Scenario() != nullptr && !Scenario()->StartingUp && Turn > 1; });
        PlayerStood.clear();
        PlayerSaysLook();
    }

    /// <summary>This player's units sent towards the other side's nearest, or stopped where they are.</summary>
    void PlayerSends(bool go)
    {
        const std::vector<std::shared_ptr<MCMover>> mine = Side(true);
        REQUIRE(!mine.empty());
        MCTacticalOrder order;

        if (!go)
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Stop, 0);
            OrderMine(order);
            return;
        }

        std::shared_ptr<MCMover> enemy;

        for (const std::shared_ptr<MCMover>& unit : Side(false))
        {
            const MCVector3D from = mine.front()->GetPosition();

            if (unit->GetTeam() != mine.front()->GetTeam() && unit->IsDisabled() == 0 &&
                (enemy == nullptr ||
                 (unit->GetPosition() - from).Magnitude() < (enemy->GetPosition() - from).Magnitude()))
            {
                enemy = unit;
            }
        }

        REQUIRE(enemy != nullptr);
        const MCWayPathPoint point{enemy->GetPosition(), true};
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        OrderMine(order);
    }

    /// <summary>Does <paramref name="order"/>; false when it ends this player's game.</summary>
    bool PlayerDoes(const std::string& order, const std::string& name)
    {
        std::istringstream words(order);
        std::string verb;
        words >> verb;
        const auto word = [&words]
        {
            std::string next;
            words >> next;
            return next;
        };

        const auto number = [&word] { return std::stoi(word()); };
        const auto rest = [&words]
        {
            std::string text;
            std::getline(words >> std::ws, text);
            return text.substr(0, text.find_last_not_of("\r ") + 1);
        };

        if (verb == "host")
        {
            // host net|public|<LAN address:port> <players> <the room's name>
            const std::string where = word();
            const bool internet = where == "net" || where == "public";
            const int32_t players = number();
            MCGamesScreen& games = PlayerGames(internet, where, name);
            games.PressHost();
            REQUIRE(games.HostWindow());
            games.HostWindow()->SetChoices({.GameName = rest(), .MaxPlayers = players, .Public = where == "public"});
            games.HostWindow()->PressHost();
            PlayerPlayTo("the room", MCTestGuest::InRoom);
        }
        else if (verb == "join")
        {
            // join net <code>, join public <the room's name>, or join <LAN address:port> <the room's name>
            const std::string where = word();
            const std::string which = rest();
            MCGamesScreen& games = PlayerGames(where == "net" || where == "public", where, name);

            if (where == "net")
            {
                games.SetCode(which);
                games.PressJoin();
            }
            else
            {
                const auto row = [&games, &which]
                {
                    const std::vector<std::string> rows = games.Seen().Rows;
                    const auto found = std::ranges::find_if(rows, [&which](const std::string& text)
                                                            { return text.starts_with(which); });
                    return found != rows.end() ? static_cast<int32_t>(found - rows.begin()) : -1;
                };

                PlayerPlayTo("the room on the list", [&row] { return row() >= 0; });
                MCTestGuest::JoinLanRow(games, row());
            }

            PlayerPlayTo("the room, or a word why not",
                         []
                         {
                             const std::string dialog = MCTestGuest::DialogText();
                             return (MCTestGuest::InRoom() && MCTestGuest::InSession()) ||
                                    (!dialog.empty() && !dialog.starts_with("Joining the game"));
                         });
            REQUIRE(MCTestGuest::InRoom());
        }
        else if (verb == "list")
        {
            PlayerGames(true, "", name); // INTERNET's list, left open: STATE says its rows
        }
        else if (verb == "seat")
        {
            const uint32_t id = PlayerCalled(word())->Id;
            const int8_t team = static_cast<int8_t>(number());
            const int8_t slot = static_cast<int8_t>(number());

            // Someone who has just come has no row in the room for a moment, and can't be moved before it.
            PlayerPlayTo("the player's place",
                         [id, team, slot]
                         {
                             MCRoomModel& room = GlobalLog()->Room;
                             room.Assign(id, team, slot);
                             return team == 0 ? std::ranges::find(room.Team1Players, id) == room.Team1Players.end() &&
                                                    std::ranges::find(room.Team2Players, id) == room.Team2Players.end()
                                              : (team == 1 ? room.Team1Players : room.Team2Players).at(slot) == id;
                         });
        }
        else if (verb == "points")
        {
            for (const int8_t team : {MCRoomModel::Team1, MCRoomModel::Team2})
            {
                MCRoomScreen::TypePoints(team, word());
            }
        }
        else if (verb == "map")
        {
            GlobalLog()->Room.ChooseMission(word());
        }
        else if (verb == "begin")
        {
            const MCGuiHandle<MCRoomScreen> screen = RoomScreen();
            REQUIRE(screen);
            PlayerPlayTo("BEGIN PLANNING", [&screen] { return screen->Seen().CanBegin; });
            screen->PressBegin();
        }
        else if (verb == "deploy")
        {
            PlayerDeploys();
        }
        else if (verb == "go" || verb == "stop")
        {
            PlayerSends(verb == "go");
        }
        else if (verb == "look")
        {
            PlayerSaysLook();
        }
        else if (verb == "play")
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::duration<float>(std::stof(word()));
            PlayerPlayTo("the time", [until] { return std::chrono::steady_clock::now() >= until; });
        }
        else if (verb == "end")
        {
            // The match over by a result (BothSidesLost, or 1: team 1 won, 2: team 2 won), as its script says it.
            const std::string result = word();
            ScenarioResult = result.empty() ? BothSidesLost : static_cast<uint32_t>(std::stoi(result));
            MultiPlayer()->SendEndScenario(static_cast<int32_t>(ScenarioResult));
        }
        else if (verb == "abort")
        {
            Mission()->EndScenarioRequested = -1;
            ScenarioResult = BothSidesLost;
        }
        else if (verb == "rematch" || verb == "done")
        {
            PlayerPlayTo("the results", PlayerResultsUp);
            MCResultsScreen& results = MCResultsMenu::Screen()->get();

            if (verb == "rematch")
            {
                PlayerPlayTo("REMATCH offered", [&results] { return results.RematchShown(); });
            }

            PlayerSay("PRESSED " + verb);
            verb == "rematch" ? results.Rematch() : results.MoveOn();
            PlayerAt(verb);
            PlayerPlayTo("the results gone", [] { return Scenario() == nullptr && GlobalLog() != nullptr; });
        }
        else if (verb == "arm")
        {
            // arm <start|planning|end|results|rematch|done> <crash|stall> [seconds]
            PlayerArmed = rest();
        }
        else if (verb == "stall")
        {
            PlayerArmed = "now stall " + word();
            PlayerAt("now");
        }
        else if (verb == "wrong-team")
        {
            PlayerWrongTeam = word();
        }
        else if (verb == "ok" || verb == "cancel")
        {
            // In real time: the tests' own press runs two seconds of the game's clock at once, and START's wait for a player
            // it goes on without (that clock's) was over before his removal (the real one's), so it asked again.
            constexpr std::chrono::seconds Closing{1};
            REQUIRE(MCRmlDialogs::Shown());
            verb == "ok" ? MCRmlDialogs::Dialog()->PressMain() : MCRmlDialogs::Dialog()->PressOther();
            const auto from = std::chrono::steady_clock::now();

            while (MCRmlDialogs::Shown() && std::chrono::steady_clock::now() - from < Closing)
            {
                PlayerFrame();
            }
        }
        else if (verb == "leave")
        {
            RoomScreen()->PressLeave();
        }
        else if (verb == "crash")
        {
            std::_Exit(0);
        }
        else if (verb == "quit")
        {
            StopGame();
            return false;
        }
        else
        {
            FAIL(std::format("no such order: {}", order));
        }

        return true;
    }
}

TEST_CASE_ISOLATED("tool: --room-player plays a room by orders, on a machine of its own")
{
    const std::optional<std::string_view> given = MCTest::Option("room-player");
    const std::optional<std::string_view> named = MCTest::Option("room-name");

    if (!given.has_value() || !named.has_value() || !MCTestGame::Available())
    {
        return;
    }

    const std::filesystem::path folder = MCFileSystem::FromUtf8(*given);
    const std::string name(*named);
    std::filesystem::create_directories(folder);
    PlayerSaid.open(folder / "said.txt", std::ios::app);
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    MCInternetGame::Setup({.Open = [](const std::string& url) { return MCOpenWebSocket(url); },
                           .Version = std::string(MCTestVersion::Shown())});
#ifdef TRIAL_KEEPS_ROOM
    MCSayKeepsRoomForTests(!MCTest::Option("room-old").has_value());
#endif
    PlayerSay(std::format("READY {} on {}", name, MCTestVersion::Shown()));

    for (int32_t next = 1;;)
    {
        PlayerFrame();
        const std::filesystem::path order = folder / std::format("order-{:03}", next);

        if (!std::filesystem::exists(order))
        {
            continue;
        }

        std::string text;
        std::getline(std::ifstream(order), text);
        ++next;
        PlayerSay(std::format("ORDER {}: {}", next - 1, text));

        try
        {
            const bool goesOn = PlayerDoes(text, name);
            PlayerSay(std::format("DID {}: {}", next - 1, text));

            if (!goesOn)
            {
                break;
            }
        }
        catch (const MCTest::RequireFailed&)
        {
            PlayerSay(std::format("FAILED {}: {}; {}", next - 1, text, PlayerState().dump()));
        }
    }

    // As the game's end does: its leaving said to the session and the service.
    if (MultiPlayer() != nullptr && MultiPlayer()->SessionManager != nullptr)
    {
        MultiPlayer()->SessionManager->EndInternet(std::chrono::seconds(3));
    }

    PlayerSay("ENDED");
}
