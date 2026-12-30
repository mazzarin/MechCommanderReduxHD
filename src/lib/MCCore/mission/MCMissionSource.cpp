#include "mission/MCMissionSource.h"

#include "mission/MCBuildingLabels.h"
#include "mission/MCMissionEventFields.h"
#include "mission/MCMissionFields.h"
#include "mission/MCMissionOrderFields.h"
#include "network/MCMapNeeds.h"

#include <algorithm>
#include <format>
#include <functional>
#include <numeric>
#include <set>
#include <span>
#include <utility>

using namespace MCMissionFields;

namespace
{
    constexpr std::string_view FormatKey = "format";
    constexpr std::string_view KindKey = "kind";
    constexpr std::string_view OrdersKey = "orders";
    constexpr std::string_view ControlsKey = "controls";
    constexpr std::string_view TargetsKey = "targets";
    constexpr std::string_view NumberKey = "number";
    constexpr std::string_view TypeKey = "type";
    constexpr std::string_view WithdrawnKey = "withdrawn count";
    constexpr std::string_view ClearKey = "clear of enemies";
    constexpr std::string_view WithPrimariesKey = "lost once primaries are won";
    constexpr std::string_view ForceKey = "force";
    constexpr std::string_view SalvageKey = "salvage";
    constexpr std::string_view LabelKey = "label";
    constexpr std::string_view TimeLimitKey = "time limit";
    constexpr std::string_view RewardKey = "reward";

    /// <summary>The degrees between two of an escort's sides, and in a whole turn (MCEscortDirection).</summary>
    constexpr int32_t DegreesASide = 45;
    constexpr int32_t WholeTurn = 360;

    // The description of each structure, read and written alike: TIo is a reader with the structure to fill, or a
    // writer with the one to write.

    constexpr std::string_view BriefingKey = "briefing";

    constexpr auto DescribeBriefing = [](auto& io, auto& briefing)
    {
        io.Text("objectives", briefing.Objectives, MCNeed::May, MCMissionLimit::Briefing);
        io.Text("description", briefing.Description, MCNeed::May, MCMissionLimit::Briefing);
        io.Text("tactical warnings", briefing.TacticalWarnings, MCNeed::May, MCMissionLimit::Briefing);
        io.Text("tactical notices", briefing.TacticalNotices, MCNeed::May, MCMissionLimit::Briefing);
    };

    template <typename TIo, typename T> void DescribeTeam(TIo& io, T& team, MCMissionKind kind)
    {
        const bool solo = kind == MCMissionKind::Solo;
        const MCMissionTeam start;
        io.Number("resource points", team.ResourcePoints, 0, MCMissionLimit::ResourcePoints, start.ResourcePoints);
        io.Number("drop weight", team.DropWeight, MCMissionLimit::DropWeightLeast, MCMissionLimit::DropWeight,
                  start.DropWeight);
        io.Number("small artillery", team.SmallArtillery, 0, MCMissionLimit::Strikes);
        io.Number("large artillery", team.LargeArtillery, 0, MCMissionLimit::Strikes);
        io.Number("sensor probes", team.SensorProbes, 0, MCMissionLimit::Strikes);

        if (solo)
        {
            io.Number("camera drones", team.CameraDrones, 0, MCMissionLimit::Strikes);
            return;
        }

        io.Thing(BriefingKey, team.Briefing,
                 [](auto& inside, auto& briefing)
                 {
                     inside.Text("title", briefing.Title, MCMissionLimit::Title);
                     DescribeBriefing(inside, briefing);
                 });
    }

    template <typename TIo, typename T> void DescribeBuilding(TIo& io, T& building, MCMissionKind kind)
    {
        io.Text("type", building.Type, MCNeed::Must, MCMissionLimit::Name);
        io.Cell("at", building.At);
        io.Word("side", building.Side, SidesOf(kind));
        // As many as there are buildings: only the map says which it can.
        io.Names(ControlsKey, building.Controls, SIZE_MAX);
        io.Text(LabelKey, building.Label, MCNeed::May, MCMissionLimit::Name);
        io.Number("animation", building.Animation, 0, MCMissionLimit::Animations);

        // A match gives nothing for one, and shows none.
        if (kind == MCMissionKind::Solo)
        {
            io.Counts(SalvageKey, building.Salvage, MCCountRange{.Least = 1, .Most = MCMissionLimit::Salvage});
            io.Flag("left alone", building.IsLeftAlone);
        }
    }

    constexpr std::string_view EquipmentKey = "equipment";
    constexpr std::string_view UnitFileKey = "unit file";
    constexpr std::string_view PilotFileKey = "pilot file";
    constexpr std::string_view JoinsPlayerKey = "joins the player";
    constexpr std::string_view TrainCarsKey = "train cars";
    constexpr std::string_view PartsKey = "parts";
    constexpr std::string_view PilotsKey = "pilots";
    /// <summary>How many of a weapon a unit has: 0 also takes its variant's sensor, ECM or probe off it.</summary>
    constexpr MCCountRange EquipmentRange{.Most = MCForceLimit::Weapons};
    constexpr MCCountRange ForceRange{.Least = 1, .Most = MCForceLimit::Copies};
    constexpr std::array<std::string_view, 2> ShopWords = {"none", "no limit"};
    constexpr std::array<int32_t, 2> ShopNumbers = {MCShopCount::None, MCShopCount::NoLimit};
    constexpr MCCountRange ShopRange{
        .Least = 1, .Most = MCForceLimit::Copies, .Words = ShopWords, .Numbers = ShopNumbers};
    /// <summary>A shop has one of each pilot, or none.</summary>
    constexpr std::array<std::string_view, 2> ShopPilotWords = {"for sale", "none"};
    constexpr std::array<int32_t, 2> ShopPilotNumbers = {1, MCShopCount::None};
    constexpr MCCountRange ShopPilotRange{.Least = 1, .Most = 0, .Words = ShopPilotWords, .Numbers = ShopPilotNumbers};

    constexpr auto DescribeForceUnit = [](auto& io, auto& unit)
    {
        io.Text("type", unit.Type, MCNeed::Must, MCMissionLimit::Name);
        io.Number("number", unit.Number, 1, MCForceLimit::Owned, 1);
        io.Counts(EquipmentKey, unit.Equipment, EquipmentRange);
    };

    constexpr auto DescribeForce = [](auto& io, auto& force)
    {
        io.List(UnitsKey, force.Units, static_cast<size_t>(MCForceLimit::Owned), DescribeForceUnit);
        // As many as there are: only the game's files say which.
        io.Names(PilotsKey, force.Pilots, SIZE_MAX);
        io.Counts(PartsKey, force.Parts, ForceRange);
    };

    constexpr auto DescribeShop = [](auto& io, auto& shop)
    {
        io.Word("starts with", shop.Start, MCShopStarts);
        io.Counts(UnitsKey, shop.Units, ShopRange);
        io.Counts(PartsKey, shop.Parts, ShopRange);
        io.Counts(PilotsKey, shop.Pilots, ShopPilotRange);
    };

    template <typename TIo, typename T> void DescribeUnit(TIo& io, T& unit, MCMissionKind kind)
    {
        io.Text("type", unit.Type, MCNeed::Must, MCMissionLimit::Name);
        io.Cell("at", unit.At);
        io.Word("side", unit.Side, SidesOf(kind), MCNeed::Must);
        io.Word("facing", unit.Facing, MCMissionWords::Facings, MCNeed::May);
        io.Word("pilot", unit.Pilot, MCMissionWords::Pilots);
        io.Word("color", unit.Color, MCMissionWords::Colors);
        io.Counts(EquipmentKey, unit.Equipment, EquipmentRange);
        io.Entry("comes in at", unit.Entry);
        io.Number("repairs at", unit.RepairsAt, 1, MCMissionLimit::Percent);
        io.Flag("focus fire", unit.FocusFire);
        io.Text("script", unit.Script, MCNeed::May, MCMissionLimit::Name);
        io.Text(UnitFileKey, unit.UnitFile, MCNeed::May, MCMissionLimit::UnitFile);
        io.Text(PilotFileKey, unit.PilotFile, MCNeed::May, MCMissionLimit::Name);
        io.Number("body", unit.Body, 1, MCMissionLimit::GameType);

        // A match numbers its units without gaps, and has no player who gets some.
        if (kind == MCMissionKind::Solo)
        {
            io.Flag(JoinsPlayerKey, unit.JoinsPlayer);
            io.Number("group", unit.Group, 1, MCMissionLimit::Groups);
            io.Number("place in group", unit.PlaceInGroup, 1, MCMissionLimit::UnitsInGroup);
            io.Number("shift x", unit.Shift.X, -MCMissionLimit::Shift, MCMissionLimit::Shift);
            io.Number("shift y", unit.Shift.Y, -MCMissionLimit::Shift, MCMissionLimit::Shift);
            io.Number("shift rotation", unit.Shift.Rotation, -MCMissionLimit::Rotation, MCMissionLimit::Rotation);
        }

        // Attack from where it stands is what a unit without orders does, and what a new one has.
        const bool isAlone = unit.Then.empty();
        io.OneOrMore(OrdersKey, unit.Orders, unit.Then, MCMissionLimit::Orders,
                     [isAlone](auto& inside, auto& orders)
                     {
                         if constexpr (std::is_const_v<std::remove_reference_t<decltype(orders)>>)
                         {
                             if (isAlone && orders == MCMissionOrders{})
                             {
                                 return;
                             }
                         }

                         DescribeOrders(inside, orders);
                     });
    }

    /// <summary>The area an objective moves to, and who must be in it.</summary>
    constexpr auto DescribeArea = [](auto& io, auto& objective)
    {
        constexpr int32_t RadiusStart = 75;
        io.Cell("at", objective.At);
        io.Number("radius", objective.Radius, 1, MCMissionLimit::AreaRadius, RadiusStart);
        io.Flag("enemies allowed", objective.SaysEnemiesAllowed);

        if (!objective.SaysEnemiesAllowed)
        {
            io.Word(WhoKey, objective.Who, MCMissionWords::Movers, MCNeed::May);
            io.Flag(ClearKey, objective.ClearOfEnemies);
        }
        else if constexpr (!std::is_const_v<std::remove_reference_t<decltype(objective)>>)
        {
            objective.Who = MCObjectiveMover::AllUnits;
            objective.ClearOfEnemies = true;
        }
    };

    constexpr auto DescribeObjective = [](auto& io, auto& objective)
    {
        DescribeKind(io, "do", objective.Do, MCMissionWords::Objectives, MCNeed::Must);
        io.Text("description", objective.Description, MCNeed::May, MCMissionLimit::Objective);

        if (MCObjectiveHasTargets(objective.Do))
        {
            io.Names(TargetsKey, objective.Targets, MCMissionLimit::Targets);
        }

        if (objective.Do == MCObjectiveKind::GuardForce)
        {
            io.Word(ForceKey, objective.Force, MCMissionWords::Forces, MCNeed::May);
        }

        if (MCObjectiveHasNumber(objective.Do))
        {
            io.Number(NumberKey, objective.Number, 1, MCMissionLimit::ForceUnits);
        }

        if (MCObjectiveHasType(objective.Do))
        {
            io.Text(TypeKey, objective.Type, MCNeed::May, MCMissionLimit::Name);
        }

        if (MCObjectiveMayCountWithdrawn(objective.Do))
        {
            io.Flag(WithdrawnKey, objective.WithdrawnCount);
        }

        if (objective.Do == MCObjectiveKind::ByEvents)
        {
            io.Flag("own script", objective.IsByScript);
        }

        if (objective.Do == MCObjectiveKind::MoveToArea)
        {
            DescribeArea(io, objective);
        }

        io.Minutes(TimeLimitKey, objective.TimeLimit, MCMissionLimit::ObjectiveMinutesLeast,
                   MCMissionLimit::TimeLimitMinutes);
        io.Number(RewardKey, objective.Reward, 0, MCMissionLimit::ResourcePoints);
        io.Flag("primary", objective.Primary, true);
        io.Flag(WithPrimariesKey, objective.EndsWithPrimaries);
        io.Flag("marker", objective.Marker);
        io.Flag("complete previous", objective.AfterPrevious);
    };

    /// <summary>The ways of a drop zone, which is its place alone without either.</summary>
    constexpr auto DescribeFormation = [](auto& io, auto& zone)
    {
        io.Word("facing", zone.Formation.Facing, MCMissionWords::Ways, MCNeed::May);
        io.Word("square", zone.Formation.Square, MCMissionWords::Ways, MCNeed::May);
    };

    constexpr auto DescribeSoloZone = [](auto& io, auto& zone)
    {
        DescribeFormation(io, zone);
        io.Number("units", zone.Formation.Units, 1, MCDropZone::Units, MCDropZone::Units);
        io.Number("shift x", zone.Formation.First.X, -MCMissionLimit::Shift, MCMissionLimit::Shift);
        io.Number("shift y", zone.Formation.First.Y, -MCMissionLimit::Shift, MCMissionLimit::Shift);
        io.Offsets("others", zone.Formation.Rest, MCMissionLimit::FromFirst);
    };

    constexpr auto DescribeTrainCar = [](auto& io, auto& car)
    {
        io.Text("file", car.File, MCNeed::Must, MCMissionLimit::Name);
        io.Number("train", car.Train, 1, MCMissionLimit::Trains, 1);
        io.Number("x", car.X, -MCMissionLimit::FromMiddle, MCMissionLimit::FromMiddle);
        io.Number("y", car.Y, -MCMissionLimit::FromMiddle, MCMissionLimit::FromMiddle);
        io.Number("rotation", car.Rotation, -MCMissionLimit::Rotation, MCMissionLimit::Rotation);
    };

    constexpr auto DescribeMission = [](auto& io, auto& mission)
    {
        const MCMissionKind kind = mission.Kind;
        const bool match = kind == MCMissionKind::Match;
        const auto team = [kind](auto& inside, auto& value) { DescribeTeam(inside, value, kind); };
        io.Text("title", mission.Title, MCNeed::May, MCMissionLimit::Title);

        if (match)
        {
            io.Text("description", mission.Description, MCNeed::May, MCMissionLimit::Description);
        }
        else
        {
            io.Thing(BriefingKey, mission.Teams[0].Briefing, DescribeBriefing);
        }

        io.Word("time of day", mission.TimeOfDay, MCMissionWords::TimesOfDay, MCNeed::May);
        io.Word("weather", mission.Weather, MCMissionWords::Weathers, MCNeed::May);
        io.Number("music track", mission.MusicTrack, 1, MCMissionLimit::MusicTracks);
        io.Minutes(TimeLimitKey, mission.TimeLimit, MCMissionLimit::TimeLimitMinutesLeast,
                   MCMissionLimit::TimeLimitMinutes);

        // A match's two teams, a member each; a solo mission's player alone.
        const auto teams = [&](std::string_view key, auto& values, auto&& describe)
        {
            io.Thing(key, values,
                     [&](auto& inside, auto& both)
                     {
                         for (size_t i = 0; i < both.size(); i++)
                         {
                             describe(inside, MCMissionWords::Teams[i], both[i]);
                         }
                     });
        };

        if (match)
        {
            teams("teams", mission.Teams,
                  [&](auto& inside, std::string_view key, auto& value) { inside.Thing(key, value, team); });
            io.Thing("third side", mission,
                     [](auto& inside, auto& value)
                     {
                         inside.Text("name", value.ThirdSide, MCNeed::May, MCThirdSideNameMost,
                                     MCMissionSource{}.ThirdSide);
                         inside.Word("fights", value.ThirdSideFights, MCMissionWords::ThirdSideFights, MCNeed::May);
                     });
            io.Options("match options", mission.MatchOptions);
            teams("drop zones", mission.DropZones, [](auto& inside, std::string_view key, auto& value)
                  { inside.Places(key, value, MCMissionLimit::DropZones, DescribeFormation); });
        }
        else
        {
            io.Word("technology base", mission.TechnologyBase, MCMissionWords::TechnologyBases, MCNeed::May);
            io.Thing("settings", mission.Teams[0], team);
            io.Thing(ForceKey, mission.Force, DescribeForce);
            io.Thing("shop", mission.Shop, DescribeShop);
            io.Places("drop zones", mission.DropZones[0], MCMissionLimit::DropZones, DescribeSoloZone);
        }

        io.Named(BuildingsKey, mission.Buildings,
                 [kind](auto& inside, auto& value) { DescribeBuilding(inside, value, kind); });
        io.Named(UnitsKey, mission.Units, [kind](auto& inside, auto& value) { DescribeUnit(inside, value, kind); });

        if (match)
        {
            teams(ObjectivesKey, mission.Objectives, [](auto& inside, std::string_view key, auto& value)
                  { inside.List(key, value, MCMissionLimit::Objectives, DescribeObjective); });
        }
        else
        {
            io.List(TrainCarsKey, mission.TrainCars, MCMissionLimit::TrainCars, DescribeTrainCar);
            io.List(ObjectivesKey, mission.Objectives[0], MCMissionLimit::Objectives, DescribeObjective);
        }

        io.Named(EventsKey, mission.Events, [kind](auto& inside, auto& value) { DescribeEvent(inside, value, kind); });
        io.Cells("markers", mission.Markers, MCMissionLimit::Markers);
    };

    /// <summary>
    /// The checks between a text's things, once all are read: a name is one thing's, a name used is something's, and
    /// orders and objectives have what they're about.
    /// </summary>
    class MCMissionChecks : private MCOrderChecks
    {
        /// <summary>What the game would stop at as the mission starts.</summary>
        void TrainCars()
        {
            std::set<int32_t> trains;

            for (size_t i = 0; i < _mission.TrainCars.size(); i++)
            {
                const MCMissionTrainCar& car = _mission.TrainCars[i];
                const std::string path = std::format("{}/{}", TrainCarsKey, i + 1);
                const bool isFirst = trains.insert(car.Train).second;

                if (!MCIsTrainCarFile(car.File))
                {
                    Note(path + "/file", std::format("the game has no train car {}: use one of {}", Quoted(car.File),
                                                     Listed(MCTrainCarFiles)));
                }

                if (isFirst && !std::ranges::contains(MCTrainWays, car.Rotation))
                {
                    Note(path + "/rotation",
                         std::format("the first car of train {} points along its track: use 45, -45, 135 or -135",
                                     car.Train));
                }
            }

            // Each once and in order, so the last is their count.
            if (!trains.empty() && *trains.rbegin() != static_cast<int32_t>(trains.size()))
            {
                Note(std::string(TrainCarsKey), "number the trains 1, 2, 3 and so on: each one needs a car");
            }
        }

    public:
        using MCOrderChecks::MCOrderChecks;

        void Run()
        {
            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                const std::string path = std::format("{}/{}", BuildingsKey, building.Name);

                if (_mission.FindUnit(building.Name).has_value())
                {
                    Note(path, std::format("a building and a unit are both named {}", Quoted(building.Name)));
                }

                // The mission's file keeps it on a line, between quotation marks.
                if (!MCBuildingLabels::CanBe(building.Label))
                {
                    Note(std::format("{}/{}", path, LabelKey),
                         std::format(
                             "the label of {} can't have a \" or a line break, or the words [Campaign] or FITend",
                             Quoted(building.Name)));
                }

                for (size_t i = 0; i < building.Controls.size(); i++)
                {
                    const std::string at = std::format("{}/{}/{}", path, ControlsKey, i);

                    if (building.Controls[i] == building.Name)
                    {
                        Note(at, std::format("{} can't control itself", Quoted(building.Name)));
                    }
                    else
                    {
                        Building(at, building.Controls[i]);
                    }
                }
            }

            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                AllOrders(unit);
            }

            TrainCars();

            if (const std::optional<std::string> mistake =
                    MCJoiningMistake(std::ranges::count(_mission.Units, true, &MCMissionUnitSource::JoinsPlayer),
                                     _mission.DropZones[0].size());
                mistake.has_value())
            {
                Note(UnitsKey, *mistake);
            }

            const bool match = _mission.Kind == MCMissionKind::Match;

            if (match && _mission.Teams[0].Briefing.Title.has_value())
            {
                Note("teams/team 1/briefing/title", "team 1's title is the mission's own \"title\"");
            }

            // As the game has it, whose letters are a byte each: its length is counted in them.
            if (const std::string name = MCWindows1252::BytesOf(_mission.ThirdSide).value_or(_mission.ThirdSide);
                match && MCThirdSideNameOf(name) != name)
            {
                Note("third side/name", "third side: \"name\" can't be empty, or have a \" in it or a space at an end");
            }

            if (const std::optional<std::string> tooMany = MCTooManyUnits(_mission.Force); tooMany.has_value())
            {
                Note(std::format("{}/{}", ForceKey, UnitsKey), std::format("{}: {}", ForceKey, *tooMany));
            }

            // The game's list holds the teams' together.
            if (const size_t team1 = _mission.Objectives[0].size(), team2 = _mission.Objectives[1].size();
                team1 + team2 > MCMissionLimit::Objectives)
            {
                Note(ObjectivesKey, std::format("a match holds {} objectives: team 1 has {} and team 2 has {}",
                                                MCMissionLimit::Objectives, team1, team2));
            }

            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                for (size_t i = 0; i < _mission.Objectives[team].size(); i++)
                {
                    const std::string inTeam = match ? std::format("/{}", MCMissionWords::Teams[team]) : "";
                    Objective(std::format("{}{}/{}", ObjectivesKey, inTeam, i + 1), _mission.Objectives[team], i);
                }
            }
        }

    private:
        void AllOrders(const MCMissionUnitSource& unit)
        {
            const std::string path = std::format("{}/{}/{}", UnitsKey, unit.Name, OrdersKey);

            if (unit.Side == MCMapSide::Neutral)
            {
                Note(std::format("{}/{}/side", UnitsKey, unit.Name),
                     std::format("{}: a unit has a side, not \"neutral\"", unit.Name));
            }

            if (!unit.UnitFile.empty() && unit.Equipment.has_value())
            {
                Note(
                    std::format("{}/{}/{}", UnitsKey, unit.Name, EquipmentKey),
                    std::format("{}: a unit with a {} has the equipment of that file", unit.Name, Quoted(UnitFileKey)));
            }

            if (unit.JoinsPlayer && (unit.Side != MCMapSide::Team1 || unit.Entry != MCUnitEntry::Asleep))
            {
                Note(std::format("{}/{}/{}", UnitsKey, unit.Name, JoinsPlayerKey),
                     std::format("{}: {} is for an \"allied\" unit that \"comes in at\" \"asleep\"", unit.Name,
                                 Quoted(JoinsPlayerKey)));
            }

            std::vector<std::reference_wrapper<const MCMissionOrders>> orders = {unit.Orders};
            orders.insert(orders.end(), unit.Then.begin(), unit.Then.end());
            std::vector<std::string> paths;

            for (size_t i = 0; i < orders.size(); i++)
            {
                paths.push_back(unit.Then.empty() ? path : std::format("{}/{}", path, i + 1));
            }

            OrderList(std::format("{}: ", unit.Name), std::span(&unit.Name, 1), orders, paths);
        }

        void Objective(const std::string& path, const std::vector<MCMissionObjective>& objectives, size_t place)
        {
            const MCMissionObjective& objective = objectives[place];
            const std::string_view word = MCMissionWords::Objectives[static_cast<size_t>(objective.Do)];
            const bool units = MCObjectiveHasUnits(objective.Do);

            if ((units || MCObjectiveHasBuildings(objective.Do)) && objective.Targets.empty())
            {
                Note(path, std::format("{} needs {}", Quoted(word), Quoted(TargetsKey)));
            }

            for (size_t i = 0; i < objective.Targets.size(); i++)
            {
                const std::string at = std::format("{}/{}/{}", path, TargetsKey, i);
                units ? Unit(at, objective.Targets[i]) : Building(at, objective.Targets[i]);
            }

            if (objective.Do == MCObjectiveKind::MoveToArea && !objective.At.has_value())
            {
                Note(path, std::format("{} needs \"at\"", Quoted(word)));
            }

            if (objective.AfterPrevious && place == 0)
            {
                Note(path, "the first objective has none before it to complete");
            }

            ObjectiveNumber(path, objective);

            if (objective.ClearOfEnemies && objective.Who == MCObjectiveMover::OneUnit)
            {
                Note(std::format("{}/{}", path, ClearKey),
                     std::format("{} needs {} {} or {}", Quoted(ClearKey), Quoted(WhoKey),
                                 Quoted(MCMissionWords::Movers[MCObjectiveMover::AllUnits]),
                                 Quoted(MCMissionWords::Movers[MCObjectiveMover::AllAllies])));
            }

            if (objective.EndsWithPrimaries &&
                (objective.Primary || std::ranges::none_of(objectives, &MCMissionObjective::Primary)))
            {
                Note(std::format("{}/{}", path, WithPrimariesKey),
                     std::format("{} is for an objective that isn't primary, with one that is",
                                 Quoted(WithPrimariesKey)));
            }

            if (_mission.Kind == MCMissionKind::Match)
            {
                ObjectiveInMatch(path, objective);
            }
        }

        /// <summary>The number an objective gives, and what goes with it. (How many there are is the map's: MCMapProblems.h.)</summary>
        void ObjectiveNumber(const std::string& path, const MCMissionObjective& objective)
        {
            const std::string_view word = MCMissionWords::Objectives[static_cast<size_t>(objective.Do)];

            if (objective.Do == MCObjectiveKind::DestroyEnemies && objective.Number == 0 && objective.Type.empty())
            {
                Note(path, std::format("{} needs {} or {}; for every one there is {}", Quoted(word), Quoted(NumberKey),
                                       Quoted(TypeKey), Quoted(MCMissionWords::Objectives.front())));
            }

            if (objective.WithdrawnCount && !objective.Type.empty())
            {
                Note(std::format("{}/{}", path, WithdrawnKey),
                     std::format("{} doesn't go with {}", Quoted(WithdrawnKey), Quoted(TypeKey)));
            }

            if (MCObjectiveHasTargets(objective.Do) &&
                objective.Number > static_cast<int32_t>(objective.Targets.size()))
            {
                Note(std::format("{}/{}", path, NumberKey),
                     std::format("{}: {} is {}, and it has {} {}", Quoted(word), Quoted(NumberKey), objective.Number,
                                 objective.Targets.size(), Quoted(TargetsKey)));
            }
        }

        /// <summary>What only a solo mission has: allies, and units of types the map maker knows.</summary>
        void ObjectiveInMatch(const std::string& path, const MCMissionObjective& objective)
        {
            if (objective.Do == MCObjectiveKind::GuardForce && objective.Force == MCObjectiveForce::Allies)
            {
                Note(std::format("{}/{}", path, ForceKey), "a match has no allies: a unit's side is one of its teams");
            }

            if (objective.Do == MCObjectiveKind::MoveToArea && objective.Who == MCObjectiveMover::AllAllies)
            {
                Note(std::format("{}/{}", path, WhoKey), "a match has no allies: a unit's side is one of its teams");
            }

            if (objective.Reward > 0)
            {
                Note(std::format("{}/{}", path, RewardKey),
                     std::format("{} is a solo mission's: a match's players aren't paid", Quoted(RewardKey)));
            }

            if (!objective.Type.empty())
            {
                Note(std::format("{}/{}", path, TypeKey),
                     std::format("a match's players choose their units, so {} is a solo mission's; name the map's own "
                                 "in {}",
                                 Quoted(TypeKey), Quoted(TargetsKey)));
            }
        }
    };

    /// <summary>
    /// The letters to change, add, take out or swap with the next to make <paramref name="b"/> of <paramref name="a"/>.
    /// </summary>
    size_t Distance(std::string_view a, std::string_view b)
    {
        // The rows for the letters of a up to the last, the one before it and this one.
        std::vector<size_t> twoBack(b.size() + 1);
        std::vector<size_t> oneBack(b.size() + 1);
        std::vector<size_t> row(b.size() + 1);
        std::iota(row.begin(), row.end(), size_t{0});

        for (size_t i = 0; i < a.size(); i++)
        {
            std::swap(twoBack, oneBack);
            std::swap(oneBack, row);
            row[0] = i + 1;

            for (size_t j = 0; j < b.size(); j++)
            {
                row[j + 1] = std::min({oneBack[j] + (a[i] == b[j] ? 0 : 1), row[j] + 1, oneBack[j + 1] + 1});

                if (i > 0 && j > 0 && a[i] == b[j - 1] && a[i - 1] == b[j])
                {
                    row[j + 1] = std::min(row[j + 1], twoBack[j - 1] + 1);
                }
            }
        }

        return row.back();
    }

    MCOrderedJson JsonOf(const MCMissionSource& mission)
    {
        MCFieldWriter writer;
        writer.Object[std::string(FormatKey)] = MCMissionFormat;
        writer.Object[std::string(KindKey)] = MCMissionWords::Kinds[static_cast<size_t>(mission.Kind)];
        DescribeMission(writer, mission);
        return std::move(writer.Object);
    }

    /// <summary>
    /// What says which members <paramref name="thing"/> of a mission's text may have: the "do" of orders or an objective, or
    /// the word a condition or an action of an event begins with. Empty for anything else.
    /// </summary>
    std::string_view KindIn(const MCOrderedJson& thing)
    {
        if (const auto what = thing.find(DoKey); what != thing.end() && what->is_string())
        {
            return what->get_ref<const std::string&>();
        }

        const std::string_view first = thing.empty() ? std::string_view() : thing.begin().key();
        const bool isWord =
            std::ranges::contains(MCEventWords::Asks, first) || std::ranges::contains(MCEventWords::Acts, first);
        return isWord ? first : std::string_view();
    }

    bool IsAnotherKind(const MCOrderedJson& before, const MCOrderedJson& after)
    {
        return KindIn(before) != KindIn(after);
    }

    /// <summary>
    /// <paramref name="mission"/> with its areas said as <paramref name="before"/>, the text it goes into, says them: an
    /// area to keep clear is "enemies allowed" in a text of before (EB-173), until something of it changes.
    /// </summary>
    MCMissionSource InOldWords(MCMissionSource mission, const MCMissionSource& before)
    {
        for (size_t team = 0; team < mission.Objectives.size(); team++)
        {
            const size_t both = std::min(mission.Objectives[team].size(), before.Objectives[team].size());

            for (size_t i = 0; i < both; i++)
            {
                MCMissionObjective& objective = mission.Objectives[team][i];
                objective.SaysEnemiesAllowed = before.Objectives[team][i].SaysEnemiesAllowed &&
                                               objective.Do == MCObjectiveKind::MoveToArea &&
                                               objective.Who == MCObjectiveMover::AllUnits && objective.ClearOfEnemies;
            }
        }

        return mission;
    }
}

int32_t MCEscortDirection::InTurn(int32_t degrees)
{
    return (degrees % WholeTurn + WholeTurn) % WholeTurn;
}

int32_t MCEscortDirection::Of(int32_t degrees)
{
    // The game's degrees go on by the unit's left, the names by its right.
    const int32_t byRight = (DegreesASide / 2 - degrees % WholeTurn + WholeTurn) % WholeTurn;
    return byRight / DegreesASide;
}

bool MCMissionOrders::Ends() const
{
    if (Until != MCOrderEnd{})
    {
        return true;
    }

    switch (Do)
    {
        case MCUnitOrder::PatrolLoop:
        case MCUnitOrder::PatrolLinear:
            return Rounds > 0;
        case MCUnitOrder::Guard:
        case MCUnitOrder::GoTo:
        case MCUnitOrder::DestroyStructure:
        case MCUnitOrder::DestroyUnit:
        case MCUnitOrder::Ambush:
        case MCUnitOrder::Escort:
            return true;
        case MCUnitOrder::Attack:
        case MCUnitOrder::Sentry:
        case MCUnitOrder::None:
        case MCUnitOrder::Withdraw:
        case MCUnitOrder::StartOver:
            return false;
    }

    return false;
}

MCOptionalRef<const MCMissionBuilding> MCMissionSource::FindBuilding(std::string_view name) const
{
    const auto found = std::ranges::find(Buildings, name, &MCMissionBuilding::Name);
    return found != Buildings.end() ? MCOptionalRef<const MCMissionBuilding>(*found) : std::nullopt;
}

bool MCMissionSource::IsToCapture(std::string_view name) const
{
    const auto captures = [name](const MCMissionObjective& objective)
    { return objective.Do == MCObjectiveKind::CaptureBuildings && std::ranges::contains(objective.Targets, name); };
    return std::ranges::any_of(Objectives, [&captures](const std::vector<MCMissionObjective>& objectives)
                               { return std::ranges::any_of(objectives, captures); });
}

bool MCMissionSource::IsTaken(std::string_view name) const
{
    const auto waits = [name](const MCMissionOrders& orders) { return orders.Until.Captured == name; };
    const auto isOrdered = [&waits](const MCMissionUnitSource& unit)
    { return waits(unit.Orders) || std::ranges::any_of(unit.Then, waits); };
    return std::ranges::contains(MCBuildingsTaken(Events), name) || std::ranges::any_of(Units, isOrdered);
}

MCOptionalRef<const MCMissionUnitSource> MCMissionSource::FindUnit(std::string_view name) const
{
    const auto found = std::ranges::find(Units, name, &MCMissionUnitSource::Name);
    return found != Units.end() ? MCOptionalRef<const MCMissionUnitSource>(*found) : std::nullopt;
}

MCTextPlace MCMissionReading::PlaceOf(std::string_view path) const
{
    while (!path.empty())
    {
        if (const auto found = Places.find(path); found != Places.end())
        {
            return found->second;
        }

        const size_t up = path.rfind('/');
        path = path.substr(0, up == std::string_view::npos ? 0 : up);
    }

    return {};
}

/// <summary>Reads <paramref name="text"/>; unless it <paramref name="isUnfinished"/>, what it says must go together.</summary>
static MCMissionReading Read(std::string_view text, bool isUnfinished)
{
    MCMissionReading reading;
    const std::expected<MCJsonNode, MCTextMistake> read = MCJsonText::Read(text);

    if (!read.has_value())
    {
        reading.Mistakes.push_back(read.error());
        return reading;
    }

    const MCTextPlaces places(text);
    MCFieldReader reader(places, *read, "", reading);

    if (!read->Value.is_object())
    {
        reader.Mistake(read->Start, "a mission must be { ... }");
        return reading;
    }

    int32_t format = 0;
    reader.Number(FormatKey, format, 1, INT32_MAX);

    if (format > MCMissionFormat)
    {
        reader.Mistake(read->Find(FormatKey)->get().Start, "this mission is from a later Redux HD: update to open it");
        return reading;
    }

    if (!read->Find(FormatKey).has_value())
    {
        reader.Mistake(read->Start, std::format("{} is missing: write {}: {}", Quoted(FormatKey), Quoted(FormatKey),
                                                MCMissionFormat));
    }

    DescribeKind(reader, KindKey, reading.Mission.Kind, MCMissionWords::Kinds, MCNeed::Must);
    DescribeMission(reader, reading.Mission);
    reader.Done();

    if (!isUnfinished)
    {
        MCMissionChecks(reading).Run();
        MCCheckEvents(reading);
    }

    std::ranges::stable_sort(reading.Mistakes, {}, [](const MCTextMistake& mistake)
                             { return std::pair(mistake.At.Line, mistake.At.Column); });
    return reading;
}

MCMissionReading MCReadMission(std::string_view text)
{
    return Read(text, false);
}

MCMissionReading MCReadUnfinishedMission(std::string_view text)
{
    return Read(text, true);
}

std::string MCMissionText(const MCMissionSource& mission, std::string_view old)
{
    if (const MCMissionReading before = MCReadMission(old); before.Mistakes.empty())
    {
        // The events are looked at in their order. The map has its units and its buildings by their places, whatever the
        // text's order.
        const MCOrderedJson was = JsonOf(before.Mission);
        const MCOrderedJson now = JsonOf(InOldWords(mission, before.Mission));
        const auto says = [&now](const std::string& text)
        {
            const MCMissionReading reading = MCReadMission(text);
            return reading.Mistakes.empty() && MCJsonText::Same(JsonOf(reading.Mission), now);
        };

        std::string text = MCJsonText::Changed(old, was, now, {.Ordered = EventsKey});

        if (text == old || says(text))
        {
            return text;
        }

        // A thing that is another kind now mayn't have what the text spelled out of the old one, as "delay": 0 of an order
        // to stay, or reads it as another value than its own.
        text = MCJsonText::Changed(old, was, now, {.Ordered = EventsKey, .IsAnother = IsAnotherKind});
        std::string fresh = says(text) ? std::string() : MCJsonText::Written(now);
        // A mission with mistakes of its own keeps its text's comments: a new text would have them too.
        return fresh.empty() || !says(fresh) ? text : fresh;
    }

    return MCJsonText::Written(JsonOf(mission));
}

bool MCIsTrainCarFile(std::string_view file)
{
    return std::ranges::contains(MCTrainCarFiles, Lower(file));
}

bool MCIsTrainEngineFile(std::string_view file)
{
    return Lower(file) == MCTrainCarFiles.front();
}

std::optional<std::string> MCJoiningMistake(int64_t joining, size_t dropZones)
{
    // Each drop zone is for a lance, and those that join are the third.
    constexpr size_t MostZones = MCPlayersUnitGroup;

    if (joining > MCUnitsForPlayer)
    {
        return std::format("at most {} units can join the player: {} do", MCUnitsForPlayer, joining);
    }

    if (joining > 0 && dropZones > MostZones)
    {
        return std::format("units that join the player are the third lance: use at most {} drop zones", MostZones);
    }

    return std::nullopt;
}

std::optional<std::string_view> MCNearestWord(std::string_view typed, const std::vector<std::string_view>& words)
{
    // A third of its letters may be wrong: "sentyr" is sentry, "hold" is nothing.
    constexpr size_t LettersAWrong = 3;
    const std::string lower = Lower(typed);
    std::optional<std::string_view> nearest;
    size_t least = std::max<size_t>(typed.size() / LettersAWrong, 1) + 1;

    for (const std::string_view word : words)
    {
        if (const size_t distance = Distance(lower, Lower(word)); distance < least)
        {
            least = distance;
            nearest = word;
        }
    }

    return nearest;
}
