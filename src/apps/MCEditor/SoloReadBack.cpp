#include "stdafx.h"

#include <algorithm>
#include <expected>
#include <format>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "BuildingLooks.h"
#include "ControlLink.h"
#include "EditorMap.h"
#include "MapOverlay.h"
#include "MissionFile.h"
#include "MissionForce.h"
#include "MissionStock.h"
#include "MissionReader.h"
#include "MissionWriteBack.h"
#include "MoverObject.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "Parameter.h"
#include "ScriptCarry.h"
#include "ScriptMistake.h"
#include "ScriptOutline.h"
#include "ScriptTranslator.h"
#include "ScriptTree.h"
#include "SoloScriptEvents.h"
#include "TileLibrary.h"
#include "UnitBrain.h"
#include "abl/MCAblIncludes.h"
#include "mission/MCKeptNames.h"
#include "platform/MCWindows1252.h"

// Port-only (Redux HD): a campaign's mission, or a solo one of 1998's editor, read back from its files
// (MissionReadBack.h). Its map maker wrote parts of its script by hand: those the editor has settings for are read as such,
// and the rest goes word for word into the copy's own part (ScriptCarry.h).

namespace
{
    constexpr std::string_view ARTILLERY_BLOCK = "Artillery";
    constexpr std::string_view BRIEFING_KEY = "BriefingFile";
    /// <summary>
    /// A saved game's packets: what the player starts with, and last what the shop sells, where the game looks for it. A save
    /// from a campaign has more between them.
    /// </summary>
    constexpr size_t PLAYER_PACKET = 0;
    constexpr size_t LEAST_PACKETS = 2;
    /// <summary>The most a force or a shop has, for a file from anywhere: the longest known has 14 KB.</summary>
    constexpr size_t MOST_OF_SAVE = 128 * 1024;
    /// <summary>The most 'Mechs, or vehicles, looked for in a saved game: more than a player can own.</summary>
    constexpr int32_t MOST_SAVED_UNITS = 100;
    /// <summary>What only the Clans' shop sells, by which 1998's editor told the two apart (SingleMap::loadMission).</summary>
    constexpr std::string_view CLAN_SHOP_SIGN = "Uller";
    /// <summary>What a save asks for an objective that events decide, in its check of it (FitAblScript.cpp).</summary>
    constexpr std::string_view NEVER = "if(false)then";
    /// <summary>An own part that does nothing, for a save's script as it is beside one.</summary>
    constexpr std::string_view EMPTY_PART = "function OwnPass;\ncode\nendfunction;\n";

    /// <summary>Reads a single-player mission.</summary>
    class SoloReader : public MissionReader
    {
    public:
        SoloReader(SingleMap& map, DaoDatabase& database, const FinishedMap& finished, const GameFileReader& read,
                   std::string_view fit)
            : MissionReader(map, database, finished, read, fit)
        {
        }

        MissionReadBack run()
        {
            putMission(_map, settings());
            readBriefing(_map.missionText, BRIEFING_KEY, "the player");
            noteUnreadFiles();

            findNumbersByCell();
            readBuildings();
            readLabels();
            const std::vector<ScriptCheck> checks = _script.checks();
            readStations(checks);
            placeBuildings();
            leaveAlone();
            readUnits();
            noteRenumbered();
            readObjectives(checks);
            _result.Mission = missionOf(_map);
            checkKept();
            checkWritten(checks);
            freeGroups();

            _result.IsScriptLost = _result.IsScriptLost || !_script.missing.empty() || _script.hasMoreFiles ||
                                   _script.hasMoreLines || !_ownBrains.empty();

            if (_notesLeftOut > 0)
            {
                _result.Notes.push_back(std::format("There are {} more differences.", _notesLeftOut));
            }

            return std::move(_result);
        }

    private:
        MCMissionTeam teamOf()
        {
            const auto strikes = [&](std::string_view key, std::string_view what)
            {
                return limited(_fit.whole(ARTILLERY_BLOCK, key), 0, MCMissionLimit::Strikes,
                               std::format("The number of {}", what));
            };

            MCMissionTeam read;
            read.DropWeight = limited(_fit.whole(CAMPAIGN_BLOCK, "MaxTonnage", read.DropWeight),
                                      MCMissionLimit::DropWeightLeast, MCMissionLimit::DropWeight, "The drop weight");
            read.SmallArtillery = strikes("NumSmallStrikes", "small artillery strikes");
            read.LargeArtillery = strikes("NumLargeStrikes", "large artillery strikes");
            read.SensorProbes = strikes("NumSensorStrikes", "sensor probes");
            read.CameraDrones = strikes("NumCameraStrikes", "camera drones");
            return read;
        }

        /// <summary>The mission's settings and drop zones; the rest is put on the map from the script.</summary>
        MCMissionSource settings()
        {
            MCMissionSource mission;
            mission.Kind = MCMissionKind::Solo;
            mission.Teams[0] = teamOf();
            readSave(mission);

            if (const int32_t limit = _fit.whole(OBJECTIVES_BLOCK, "TimeLeft"); limit > 0)
            {
                mission.TimeLimit = timeKept(limit, MCMissionLimit::TimeLimitMinutesLeast, "The time limit");
            }

            readEnvironment(mission);

            readFlags(mission);
            _flags = mission.Markers;
            readDropZones(mission, 1);
            readTrains(mission);
            findJoining();

            // The editor puts no unit in another.
            const int32_t carriers = (std::min)(_fit.whole("Elemental Carriers", "Carriers"), MOST_UNITS);

            for (int32_t carrier = 0; carrier < carriers; carrier++)
            {
                if (_fit.find(std::format("ECarrier{}", carrier), "Elemental0").has_value())
                {
                    note("An Elemental carrier has Elementals in it. In your copy they start on the ground, at "
                         "the positions that the mission gives them.");
                    break;
                }
            }

            return mission;
        }

        /// <summary>
        /// The units that join the player: those of the player's side that are asleep or can be captured, as the game has it
        /// (MCLogistics::WriteStartFile).
        /// </summary>
        void findJoining()
        {
            const int32_t parts = (std::min)(_fit.whole("Parts", "NumParts"), MOST_UNITS);

            for (int32_t part = 1; part <= parts; part++)
            {
                const std::string block = std::format("Part{}", part);

                if (_fit.find(block, "TeamID").has_value() && _fit.whole(block, "TeamID") == 0 &&
                    (_fit.whole(block, "Active", 1) == 0 || _fit.isTrue(block, "Capturable")))
                {
                    _joining.push_back(part);
                }
            }

            if (_joining.size() > MCUnitsForPlayer)
            {
                note("The game lets only {} units join the player, and leaves {} out. So does your copy.",
                     MCUnitsForPlayer, _joining.size() - MCUnitsForPlayer);
                _joining.resize(MCUnitsForPlayer);
            }

            std::vector<bool> areVehicles;

            for (const int32_t part : _joining)
            {
                // As the game tells them apart.
                const std::string file = _fit.find(std::format("Part{}", part), "ObjectProfile").value_or("");
                areVehicles.push_back(file.find_first_of("vV") != std::string::npos);
            }

            _joiningPlaces = MCJoiningPlaces(areVehicles);
        }

        int32_t unitInPlaceOf(int32_t part) const override
        {
            const auto joining = std::ranges::find(_joining, part);
            return joining != _joining.end() ? _joining[_joiningPlaces[static_cast<size_t>(joining - _joining.begin())]]
                                             : part;
        }

        /// <summary>What the player starts with and what is for sale, which a solo mission has in its saved game.</summary>
        void readSave(MCMissionSource& mission)
        {
            const std::vector<std::string> packets = savePacketsOf(_read, _finished.RoomFile);

            if (packets.size() < LEAST_PACKETS)
            {
                note("In the campaign, the player brings units and resource points. Your copy has no units for the "
                     "player, and the standard resource points. Set them in Mission > Starting Force and Mission > "
                     "Settings.");
                return;
            }

            const std::string& sold = packets.back();
            const FitText player(packets[PLAYER_PACKET]);
            mission.Teams[0].ResourcePoints =
                limited(player.whole(POINTS_BLOCK, "numPoints", mission.Teams[0].ResourcePoints), 0,
                        MCMissionLimit::ResourcePoints, "The number of resource points");

            if (packets[PLAYER_PACKET].size() > MOST_OF_SAVE || sold.size() > MOST_OF_SAVE)
            {
                note("The mission's saved game is too large to read. Your copy has no units for the player, "
                     "and has the editor's standard shop. You can set them with Mission > Starting Force and Mission > "
                     "Shop.");
                return;
            }

            const SavedUnits saved = savedUnitsOf(player, packets);
            SoloStart start =
                soloStartOf(stock(), packets[PLAYER_PACKET], sold,
                            sold.contains(CLAN_SHOP_SIGN) ? MCShopStart::Clan : MCShopStart::InnerSphere, saved);
            mission.TechnologyBase = static_cast<int32_t>(start.base);
            mission.Force = std::move(start.force);
            mission.Shop = std::move(start.shop);

            if (const UnnamedThings& special = start.notStandard; special.count > 0)
            {
                note(
                    "The player starts with {} that {} not standard. The first is {}. In your copy, each is a standard "
                    "unit of its type.",
                    counted(static_cast<size_t>(special.count), "unit", "units"), special.count == 1 ? "is" : "are",
                    inQuotes(special.first));
            }

            noteUnnamed("The player starts with", start.notInForce);
            noteUnnamed("The shop sells", start.notInShop);

            if (const int32_t gifts = FitText(sold).whole("Header", "NumGifts"); gifts > 0)
            {
                note("The shop gives the player {}. Your copy does not have {}. You can add them to Mission > Starting "
                     "Force.",
                     counted(static_cast<size_t>(gifts), "free thing", "free things"), gifts == 1 ? "it" : "them");
            }
        }

        /// <summary>The units of <paramref name="player"/> that are packets of its save.</summary>
        static SavedUnits savedUnitsOf(const FitText& player, const std::vector<std::string>& packets)
        {
            constexpr int32_t None = -1;
            SavedUnits units;

            for (const std::string_view kind : {"Mech", "Vehicle"})
            {
                for (int32_t i = 0; i < MOST_SAVED_UNITS; i++)
                {
                    std::string block = std::format("{}{}", kind, i);
                    const int32_t number = player.whole(block, "PacketNum", None);
                    // They are after the player's own packet, and before the shop's.
                    const size_t packet = PLAYER_PACKET + 1 + static_cast<size_t>((std::max)(number, 0));

                    if (number >= 0 && packet + 1 < packets.size() && packets[packet].size() <= MOST_OF_SAVE)
                    {
                        units.emplace(std::move(block), packets[packet]);
                    }
                }
            }

            return units;
        }

        /// <summary>Tells of what <paramref name="has"/> that a copy won't, as the editor has no name for it.</summary>
        void noteUnnamed(std::string_view has, const UnnamedThings& things)
        {
            if (things.count > 0)
            {
                note("{} {} that your copy cannot have. The first is {}.", has,
                     counted(static_cast<size_t>(things.count), "thing", "things"), inQuotes(things.first));
            }
        }

        /// <summary>Keeps the buildings that the script doesn't use out of the copy's.</summary>
        void leaveAlone()
        {
            const std::vector<EditorObject*> unnamed = buildingsUnnamed();

            for (EditorObject* const object : unnamed)
            {
                object->isLeftAlone = true;
            }

            if (!unnamed.empty())
            {
                const bool hasTurrets =
                    std::ranges::any_of(unnamed, [](const EditorObject* object)
                                        { return objectIdClass(object->id) == OBJECT_CLASS_TURRET; });
                note("The script does not use {} on the map. The first is the {} at {}. Your copy keeps them the "
                     "same.{}",
                     counted(unnamed.size(), "building", "buildings"), objectTypeName(unnamed.front()->id),
                     placeName(*unnamed.front()), hasTurrets ? " The turrets fight for the enemy." : "");
            }
        }

        /// <summary>
        /// Whether a car of the file <paramref name="file"/> that points <paramref name="rotation"/> degrees can be the first
        /// of train <paramref name="train"/> of a copy, which has a note if not.
        /// </summary>
        bool canLead(int32_t train, const std::string& file, int32_t rotation)
        {
            const bool isOfGame = MCIsTrainCarFile(file);

            if (!isOfGame)
            {
                note("The first car of train {} has a type that the editor does not have, {}. Your copy does not "
                     "have this train.",
                     train, inQuotes(file));
            }
            else if (!std::ranges::contains(MCTrainWays, rotation))
            {
                note("The first car of train {} does not point along its track. Your copy does not have this train.",
                     train);
            }

            return isOfGame && std::ranges::contains(MCTrainWays, rotation);
        }

        /// <summary>The trains, which the editor keeps without a picture of them.</summary>
        void readTrains(MCMissionSource& mission)
        {
            constexpr std::string_view TrainsBlock = "Trains";
            const int32_t trains = (std::min)(_fit.whole(TrainsBlock, "NumTrains"), MCMissionLimit::Trains);

            // A train without its first car is left out, and those after it take its number: the game stops as a mission
            // starts at one whose first car isn't along the track, as another car of it may not be.
            int32_t kept = 0;
            bool isRenumbered = false;

            for (int32_t train = 0; train < trains; train++)
            {
                const std::string block = std::format("Train{}", train);
                const auto cars =
                    (std::min)(_fit.whole(block, "Numcars"), static_cast<int32_t>(MCMissionLimit::TrainCars));
                bool isKept = false;

                for (int32_t car = 0; car < cars; car++)
                {
                    const int32_t part = _fit.whole(block, std::format("Car{}", car));
                    const std::string place = std::format("Part{}", part);
                    const std::string file = _fit.find(place, "ObjectProfile").value_or(std::string());
                    _trainParts.insert(part);

                    if (car == 0)
                    {
                        isKept = canLead(train + 1, file, _fit.whole(place, "Rotation"));
                    }

                    if (!isKept)
                    {
                        continue;
                    }

                    if (car == 0 && _fit.number(place, "Velocity").value_or(0.0) != 0.0)
                    {
                        note("The train moves from the start. In your copy it stands still until the script moves it.");
                    }

                    if (!MCIsTrainCarFile(file))
                    {
                        note("Car {} of the train has a type that the editor does not have, {}.", car + 1,
                             inQuotes(file));
                        continue;
                    }

                    mission.TrainCars.push_back({.File = file,
                                                 .Train = kept + 1,
                                                 .X = _fit.whole(place, "PositionX"),
                                                 .Y = _fit.whole(place, "PositionY"),
                                                 .Rotation = _fit.whole(place, "Rotation")});
                }

                isRenumbered = isRenumbered || (isKept && kept != train);
                kept += isKept ? 1 : 0;
            }

            if (isRenumbered)
            {
                note("A train is not in your copy, so the trains after it have different numbers. Examine the train "
                     "numbers in the script.");
            }

            if (!mission.TrainCars.empty())
            {
                note("The editor has no pictures of trains. Your copy keeps the {} of the train, but the map does "
                     "not show them.",
                     counted(mission.TrainCars.size(), "car", "cars"));
            }
        }

        /// <summary>
        /// Not a place of the player's own force: the game leaves those out, and puts what the player brings there. Of the
        /// player's, only one that waits asleep for a script is a unit of the mission's. Nor a car of a train.
        /// </summary>
        bool isOnMap(int32_t part) const override
        {
            if (_trainParts.contains(part))
            {
                return false;
            }

            return !_fit.isTrue(std::format("Part{}", part), "PlayerPart") || std::ranges::contains(_joining, part);
        }

        void readMore(MoverObject& unit, int32_t part) override
        {
            const MCUnitSlot& slot = _slots[static_cast<size_t>(part) - 1];

            if (const auto joining = std::ranges::find(_joining, part); joining != _joining.end())
            {
                unit.joinsPlayer = true;
                // The game gives it its type's as it starts.
                unit.body = 0;
                // Whatever the mission has it do: until a script hands it over, the game has it wait.
                unit.entryTime = MCUnitEntry::Asleep;
                // As the game puts them in it.
                unit.keptPlace = {.Group = MCPlayersUnitGroup,
                                  .Role = static_cast<int32_t>(joining - _joining.begin())};
            }
            else if (slot.Group >= 0)
            {
                unit.keptPlace = {.Group = slot.Group, .Role = slot.Role};
            }
        }

        /// <summary>
        /// A unit's group and place are the editor's to choose again where no script of the map maker's own may name them,
        /// and the editor chooses the same: units fight with their group, and think in the order of their numbers.
        /// </summary>
        void freeGroups()
        {
            const auto hasScript = [](const EditorObject* object)
            { return !static_cast<const MoverObject*>(object)->script.empty(); };

            if (_result.OwnPart.has_value() || std::ranges::any_of(_map.movers, hasScript))
            {
                return;
            }

            std::vector<std::optional<MCUnitPlace>> kept;

            for (EditorObject* const object : _map.movers)
            {
                kept.push_back(std::exchange(static_cast<MoverObject*>(object)->keptPlace, std::nullopt));
            }

            _map.assignForceGroups();
            const bool isSame = std::ranges::equal(
                _map.movers, kept,
                [](const EditorObject* object, const std::optional<MCUnitPlace>& place)
                {
                    const auto& unit = *static_cast<const MoverObject*>(object);
                    return !place.has_value() || (unit.forceGroup == place->Group && unit.role == place->Role);
                });

            if (!isSame)
            {
                auto place = kept.begin();

                for (EditorObject* const object : _map.movers)
                {
                    static_cast<MoverObject*>(object)->keptPlace = *place++;
                }

                _map.assignForceGroups();
            }

            _result.Mission = missionOf(_map);
        }

        /// <summary>
        /// The game takes the player's own places out of a mission as it starts, and numbers what comes after them again: the
        /// file of the units' orders has those numbers, and so do a group's list from its sixth unit on and a train's, which
        /// the game leaves as they are (MCLogistics::WriteStartFile). A copy is read by the mission's own numbers. No mission
        /// of 1998's, nor any known of others', has a place of the player's before what these name.
        /// </summary>
        void noteRenumbered()
        {
            // The mates of a group that the game numbers again.
            constexpr int32_t Renumbered = 5;
            const auto parts = static_cast<int32_t>(_slots.size());
            int32_t before = 0;
            size_t moved = 0;
            bool isNamed = !_ordersFile.empty();

            for (int32_t part = 1; part <= parts; part++)
            {
                if (_fit.isTrue(std::format("Part{}", part), "PlayerPart"))
                {
                    before++;
                }
                else if (before > 0)
                {
                    moved++;
                    isNamed = isNamed || _trainParts.contains(part) ||
                              _slots[static_cast<size_t>(part) - 1].Role >= Renumbered;
                }
            }

            if (moved > 0 && isNamed)
            {
                note("The game gives {} other numbers than the mission does, because a place of the player is before "
                     "{}. "
                     "The orders, the groups and the trains of your copy can be different. Examine them.",
                     counted(moved, "unit", "units"), moved == 1 ? "it" : "them");
            }
        }

        /// <summary>
        /// Whether <paramref name="checks"/> do no more than "SetObjectiveStatus(0,SUCCESS); playBetty(...); VictoryLevel =
        /// VictoryLevel + 1; Objective_0_Decided = TRUE;", with the music that goes with it, or set an action's flag.
        /// </summary>
        bool onlyDecide(const MissionScript& script, const std::vector<ScriptCheck>& checks) const override
        {
            constexpr std::array<std::string_view, 5> Deciding = {"setobjectivestatus(?,@)", "playbetty(@)",
                                                                  "objective_?_decided=true",
                                                                  "obj_?_action_?_success=true", "playdigitalmusic(@)"};
            return std::ranges::all_of(checks,
                                       [&](const ScriptCheck& check)
                                       {
                                           const std::string& text = script.lines[check.line].text;
                                           return text == "victorylevel=victorylevel+1" ||
                                                  std::ranges::any_of(Deciding, [&text](std::string_view form)
                                                                      { return partsOf(text, form).has_value(); }) ||
                                                  (partsOf(text, "if(victorylevel<?)then").has_value() &&
                                                   onlyDecide(script, check.then) && check.otherwise.empty());
                                       });
        }

        Outcome outcomeOf(const std::vector<ScriptCheck>& checks, int32_t objective) const override
        {
            Outcome outcome = Outcome::Unsaid;

            for (const ScriptCheck& check : checks)
            {
                const auto set = partsOf(_script.lines[check.line].text, "setobjectivestatus(?,@)");

                if (!set.has_value() || wholeNumberOf(set->front()) != objective)
                {
                    continue;
                }

                const Outcome said = set->back() == "success"  ? Outcome::Won
                                     : set->back() == "failed" ? Outcome::Lost
                                                               : Outcome::Unknown;
                outcome = outcome == Outcome::Unsaid || outcome == said ? said : Outcome::Unknown;
            }

            return outcome;
        }

        /// <summary>
        /// What the player gets for the objective, and the time the briefing shows for it where the script goes by that too:
        /// a save's script loses the objective when its time is up.
        /// </summary>
        void readMore(Objective& objective, int32_t number, MCOptionalRef<const ScriptCheck> check) override
        {
            const std::string block = std::format("Objective{}", number);
            const std::string what = std::format("Objective {}'s", number + 1);
            objective.reward =
                limited(_fit.whole(block, "Points"), 0, MCMissionLimit::ResourcePoints, std::format("{} reward", what));
            const int32_t time = _fit.whole(block, "TimeLeft");

            if (time <= 0 || objective.timeLimit == time)
            {
                return;
            }

            if (objective.isByScript && check.has_value() && isTimed(check->get(), time))
            {
                objective.timeLimit =
                    timeKept(time, MCMissionLimit::ObjectiveMinutesLeast, std::format("{} time limit", what));
                return;
            }

            note("The briefing shows a time limit of {} for objective {}, but the script does not use it. Your copy "
                 "will not "
                 "have it.",
                 MCUnitEntryTimeText(time), number + 1);
        }

        /// <summary>Whether <paramref name="check"/> asks if <paramref name="time"/>, in seconds, is over.</summary>
        bool isTimed(const ScriptCheck& check, int32_t time) const
        {
            const std::string over = std::format("gametime>{})", time);

            if (_script.lines[check.line].text.contains(over))
            {
                return true;
            }

            const auto inside = [&](const ScriptCheck& one) { return isTimed(one, time); };
            return std::ranges::any_of(check.then, inside) || std::ranges::any_of(check.otherwise, inside);
        }

        /// <summary>One the editor has no kind for keeps its text, and the script's own check of it (<see cref="carry"/>).</summary>
        std::unique_ptr<Objective> unreadObjective(int32_t objective) override
        {
            _markers.erase(objective);
            return byScript();
        }

        /// <summary>An event puts it there (putMarkers).</summary>
        void moveMarker(int32_t number, const MCMapCell& asked, const MCMapCell& /*target*/) override
        {
            _movedMarkers.emplace(number, asked);
        }

        static std::unique_ptr<Objective> byScript()
        {
            auto objective = std::make_unique<Objective>(OBJECTIVE_BY_EVENTS);
            objective->side = MCMapSide::Team1;
            objective->isByScript = true;
            return objective;
        }

        /// <summary>
        /// Puts the mission on the map again as its text says it, which is all of it that is kept, and has the map editor's own
        /// writer write that: what the map's script does besides goes into the own part.
        /// </summary>
        void checkWritten(const std::vector<ScriptCheck>& checks)
        {
            const MCMissionReading reading = MCReadMission(MCMissionText(_result.Mission));

            for (const MCTextMistake& mistake : reading.Mistakes)
            {
                note("Your copy will not have all of the mission: {}.", mistake.What);
            }

            for (const MCTextMistake& mistake : mistakesOnMap(_map, reading))
            {
                note("The editor cannot put all of the mission on the map: {}.", mistake.What);
            }

            putMission(_map, reading.Mission);

            // One that isn't there has its note.
            if (_script.files.empty())
            {
                return;
            }

            noteOwnCalls();
            leaveToEvents(checks);
            ScriptsWords units = unitScriptsWords();
            _isUnitsWhole = units.isWhole;
            _unitsWords = std::move(units.words);
            _unitsSet = std::move(units.set);
            _isPlayerAlone = isPlayerAlone();

            // Again where an objective or a building turns out to be the script's own; no more than once for each.
            for (size_t left = _objectives.size() + _map.objects.size() + 1; left > 0; left--)
            {
                const std::expected<WrittenMission, std::string> written = writeScripts(_map, std::string(EMPTY_PART));

                if (!written.has_value())
                {
                    note("The editor cannot compare your copy with the original: {}.", written.error());
                    _result.IsScriptLost = true;
                    return;
                }

                const GameFileReader read = written->reader();
                const MissionScript script(read, WrittenMission::NAME);

                if (!compareScripts(checks, script))
                {
                    break;
                }
            }

            if (const auto byScript = std::ranges::count_if(_map.objectives, [](const Objective* objective)
                                                            { return objective->isByScript; });
                byScript > 0)
            {
                note("The script decides {} in its own way. The editor shows {} as Decided by Events. {}",
                     counted(static_cast<size_t>(byScript), "objective", "objectives"), byScript == 1 ? "it" : "them",
                     whatIsKept("Your copy cannot decide them: make events that do.",
                                "Your copy keeps how the script decides, but not the checks that end the pass.",
                                "Your copy keeps how the script decides."));
            }

            if (!_scripted.empty())
            {
                note("The script controls {} in its own way. The first is a {} at {}. {}",
                     counted(_scripted.size(), "building", "buildings"), objectTypeName(_scripted.front()->id),
                     placeName(*_scripted.front()),
                     _isByEvents
                         ? "In your copy, events do this."
                         : whatIsKept("Your copy does not do this.",
                                      "Your copy keeps this in its script file, but not the checks that end the pass.",
                                      "Your copy keeps this in its script file."));
            }

            _result.Mission = missionOf(_map);
        }

        /// <summary>
        /// The one that is so of what the script does in its own way: the copy has <paramref name="none"/> of it, all but the
        /// checks that end the pass (leaveReturns), or <paramref name="all"/>.
        /// </summary>
        std::string_view whatIsKept(std::string_view none, std::string_view some, std::string_view all) const
        {
            const bool isNone = _isPartLeftOut || (_isReturnLeftOut && !_result.OwnPart.has_value());
            return isNone ? none : _isReturnLeftOut ? some : all;
        }

        /// <summary>
        /// Takes the objectives with a save's own check of one that events decide for such: this editor wrote the script, and
        /// what decides them is in the mission's events or its own part.
        /// </summary>
        void leaveToEvents(const std::vector<ScriptCheck>& checks)
        {
            int32_t place = 0;

            for (Objective* const objective : _map.objectives)
            {
                const ScriptCheck* const check = checkOf(_script, checks, place++);
                const auto isNever = [this](const ScriptCheck& one) { return _script.lines[one.line].text == NEVER; };
                objective->isByScript =
                    objective->isByScript && (check == nullptr || std::ranges::none_of(check->then, isNever));
            }
        }

        /// <summary>
        /// Compares the map's script with <paramref name="written"/>, a save's. Where an objective that was read does something
        /// else in the two, it becomes one the script decides; else what only the map's does goes into the own part.
        /// </summary>
        /// <returns>Whether an objective changed, so that a save writes another script.</returns>
        bool compareScripts(const std::vector<ScriptCheck>& checks, const MissionScript& written)
        {
            ScriptNumbers ownOnes = ownNumbers();
            ownOnes.isPlayerAlone = _isPlayerAlone;
            ownOnes.isGone = [this](int32_t number) { return isGone(number); };
            ScriptNumbers savedOnes = writtenNumbers();
            ownOnes.isContact = [this](int32_t number) { return isTurret(number); };
            savedOnes.isContact = ownOnes.isContact;
            const ScriptMeaning own(_script, std::move(ownOnes));
            const ScriptMeaning saved(written, std::move(savedOnes));

            if (!own.isWhole() || !saved.isWhole())
            {
                note("The script is too large to compare with your copy.");
                _result.IsScriptLost = true;
                return false;
            }

            const ScriptDifferences differences = scriptDifferences(own.parts(), saved.parts());

            if (setWatchers(differences))
            {
                return true;
            }

            const ScriptOutline outline(_script);
            const ScriptOutline copy(written);
            ScriptToCarry carry;
            std::set<size_t> added;

            for (const ScriptDifference& difference : differences.onlyFirst)
            {
                // Two names for one building: the save has what the second one gives it.
                if (difference.in == nullptr || !isSetAgain(*difference.deed, *difference.in))
                {
                    addDeedLines(*difference.deed, carry.lines);
                }
            }

            for (const ScriptDifference& difference : differences.onlySecond)
            {
                addDeedLines(*difference.deed, added);
            }

            for (const ScriptChange& change : differences.changed)
            {
                carry.lines.insert(change.first->line);
                added.insert(change.second->line);
            }

            if (const std::set<std::string> about = addedThings(differences);
                leaveToScript(checks, outline, carry.lines, written, copy, added) || leaveBuildings(about) ||
                leaveTargets(about))
            {
                return true;
            }

            std::erase_if(carry.lines, [&](size_t line) { return isFrame(outline, copy, line); });
            leaveReturns(outline, carry.lines);
            putInOrder(own, saved, outline, carry);

            carry.units.insert(_unitsWords.begin(), _unitsWords.end());

            for (const std::string& word : _unitsWords)
            {
                if (const MCOptionalRef<const ScriptName> name = outline.nameOf(word); name.has_value())
                {
                    (name->get().isEveryones ? carry.used : carry.taken).insert(word);
                }
            }

            keepRest(outline, copy, carry);
            noteOrder(differences.moved);
            noteSavesOwn(differences, outline, written);
            return false;
        }

        /// <summary>
        /// Gives the map an event for the markers that aren't on their objectives' first targets, as the mission starts. The
        /// script's own objectives have theirs in the own part.
        /// </summary>
        /// <returns>Whether there is any.</returns>
        bool putMarkers()
        {
            MCMissionEvent event{.Name = "Markers", .When = {{.Ask = MCEventAsk::Time, .Seconds = 0}}};
            int32_t place = 0;

            for (const Objective* const objective : _map.objectives)
            {
                const auto moved = _movedMarkers.find(place++);

                if (moved != _movedMarkers.end() && !objective->isByScript)
                {
                    event.Do.push_back({.Act = MCEventAct::Marker, .Team = 0, .Number = place, .At = moved->second});
                }
            }

            if (event.Do.empty())
            {
                return false;
            }

            _map.events.push_back(std::move(event));
            return true;
        }

        /// <summary>
        /// Gives the map events for what they can do of <paramref name="carry"/> (SoloScriptEvents.h), and makes the own part
        /// of the rest, for the script that a save writes with those: it has more names then than <paramref name="copy"/>.
        /// </summary>
        void keepRest(const ScriptOutline& outline, const ScriptOutline& copy, ScriptToCarry& carry)
        {
            const bool hasMarkers = putMarkers();
            const ScriptAsEvents given = readScriptEvents(_map, outline, carry.lines, scriptedThings());
            const std::set<size_t>& asEvents = given.lines;
            _placeOf = given.placeOf;

            if (asEvents.empty() && !hasMarkers)
            {
                keepOwnPart(outline, copy, carry);
                return;
            }

            for (std::set<size_t>* const lines : {&carry.lines, &carry.last})
            {
                std::erase_if(*lines, [&asEvents](size_t line) { return asEvents.contains(line); });
            }

            carry.given = asEvents;

            for (const size_t line : carry.lines)
            {
                if (ScriptOutline::statementWith(outline.passes(), line).has_value())
                {
                    _leftOfPass.emplace(line, lowerOf(outline.script().lines[line].text));
                }
            }

            const std::expected<WrittenMission, std::string> written = writeScripts(_map, std::string(EMPTY_PART));

            if (!written.has_value())
            {
                note("The editor cannot compare your copy with the original: {}.", written.error());
                _result.IsScriptLost = true;
                return;
            }

            const GameFileReader read = written->reader();
            const MissionScript script(read, WrittenMission::NAME);
            keepOwnPart(outline, ScriptOutline(script), carry);
        }

        /// <summary>What the words of the mission's script stand for on the map.</summary>
        ScriptedThings scriptedThings()
        {
            std::map<int32_t, MoverObject*> byNumber;
            std::map<int32_t, MoverObject*> joining;

            for (EditorObject* const object : _map.movers)
            {
                auto& unit = static_cast<MoverObject&>(*object);

                // Its number goes by the lances that the player brings: the script's own is the mission's.
                if (unit.joinsPlayer && unit.keptPlace.has_value())
                {
                    joining.emplace(unit.keptPlace->Role, &unit);
                }
                else if (!unit.joinsPlayer)
                {
                    byNumber.emplace(_map.unitPartId(unit, unit.side), &unit);
                }
            }

            const std::vector<int32_t> numbers = MCUnitPartIds(_slots, _map.isMatchMap());
            std::map<int32_t, ScriptedUnit> units;
            const auto add = [&](int32_t number, int32_t part, MoverObject* unit)
            {
                const std::string block = std::format("Part{}", part);
                units.emplace(number, ScriptedUnit{.unit = unit,
                                                   .x = _fit.whole(block, "PositionX"),
                                                   .y = _fit.whole(block, "PositionY"),
                                                   .isAwake = _fit.whole(block, "Active", 1) != 0});
            };

            for (size_t place = 0; place < numbers.size(); place++)
            {
                if (const auto unit = byNumber.find(numbers[place]); unit != byNumber.end())
                {
                    add(numbers[place], static_cast<int32_t>(place) + 1, unit->second);
                }
            }

            // The game puts them in the lance after the player's last: 1998's scripts wake the units of both that it can be.
            for (const auto& [role, unit] : joining)
            {
                for (int32_t lance = 1; lance <= MCPlayersUnitGroup; lance++)
                {
                    add(MCUnitPartId(0, lance, role), unitInPlaceOf(_joining[static_cast<size_t>(role)]), unit);
                }
            }

            std::set<int32_t> trains;
            std::ranges::transform(static_cast<const SingleMap&>(_map).trainCars, std::inserter(trains, trains.end()),
                                   &MCMissionTrainCar::Train);
            return {.unit =
                        [units = std::move(units)](int32_t number)
                    {
                        const auto unit = units.find(number);
                        return unit != units.end() ? std::optional(unit->second) : std::nullopt;
                    },
                    .building = [this](const std::string& said) { return buildingSaid(said); },
                    .unitsWords = _unitsWords,
                    .trains = std::move(trains)};
        }

        /// <summary>
        /// Leaves out of <paramref name="lines"/>, those to carry, each statement that ends the pass, "return (x);": the own
        /// part's functions can only end themselves.
        /// </summary>
        void leaveReturns(const ScriptOutline& script, std::set<size_t>& lines)
        {
            std::vector<size_t> left;

            for (const std::vector<ScriptStatement>* const part : {&script.start(), &script.passes()})
            {
                for (const ScriptStatement& statement : *part)
                {
                    const auto first = lines.lower_bound(statement.first);
                    const auto end = lines.upper_bound(statement.last);

                    if (first == end)
                    {
                        continue;
                    }

                    if (const std::optional<size_t> line = script.returnIn(statement); line.has_value())
                    {
                        left.push_back(*line);
                        lines.erase(first, end);
                    }
                }
            }

            _isReturnLeftOut = !left.empty();
            _result.IsScriptLost = _result.IsScriptLost || _isReturnLeftOut;

            for (const size_t line : left | std::views::take(LINES_QUOTED))
            {
                const ScriptLine& said = _script.lines[line];
                note("At {}, the script ends its pass in its own way: {}. Your copy will not have this, or the check "
                     "that "
                     "it is in.",
                     _script.placeOf(said), inQuotes(said.said));
            }
        }

        /// <summary>Puts what another line of the script would undo at the end of the own part's pass (ScriptOrder).</summary>
        void putInOrder(const ScriptMeaning& own, const ScriptMeaning& saved, const ScriptOutline& script,
                        ScriptToCarry& carry)
        {
            const ScriptOrder order =
                orderOfCarried(own.parts(), saved.parts(), carry.lines,
                               [&script](std::string_view name) { return script.isScratch(name); });
            std::ranges::for_each(order.last, [&carry](const ScriptDeed* deed) { addDeedLines(*deed, carry.last); });
            _result.IsScriptLost = _result.IsScriptLost || !order.isWhole || !order.misplaced.empty();

            if (!order.isWhole)
            {
                note("The script is too large to compare with your copy.");
            }

            for (const ScriptDeed* const deed : order.misplaced | std::views::take(LINES_QUOTED))
            {
                const ScriptLine& line = _script.lines[deed->line];
                note(
                    "At {}, the script does {} between two parts that your copy does together. Your copy does it after "
                    "them, so its result can be different.",
                    _script.placeOf(line), inQuotes(line.said));
            }
        }

        /// <summary>
        /// Says which lines a save writes in another order, where the last one counts: the others do the same, whichever
        /// comes first.
        /// </summary>
        void noteOrder(const std::vector<ScriptDifference>& moved)
        {
            std::vector<ScriptDifference> counting;
            std::ranges::copy_if(moved, std::back_inserter(counting), [](const ScriptDifference& difference)
                                 { return undoEachOther(*difference.deed, *difference.in); });
            noteMoved(counting);
        }

        /// <summary>
        /// Says what a save's script does that the map's doesn't. A value for a name that the map's script doesn't have
        /// changes nothing in it.
        /// </summary>
        void noteSavesOwn(const ScriptDifferences& differences, const ScriptOutline& script,
                          const MissionScript& written)
        {
            constexpr std::string_view PlayerDead = "playerforcedead";
            std::vector<ScriptDifference> added;
            size_t failed = 0;

            for (const ScriptDifference& difference : differences.onlySecond)
            {
                const std::string& deed = difference.deed->text;
                const size_t name = deed.find_first_of("=([ ");

                if (name != std::string::npos && deed[name] == '=' && !script.declares(deed.substr(0, name)))
                {
                    continue;
                }

                // The mission is over then, so what the briefing says of them is all that is different.
                if (difference.in != nullptr && difference.in->text.contains(PlayerDead))
                {
                    failed++;
                    continue;
                }

                added.push_back(difference);
            }

            std::ranges::transform(differences.changed, std::back_inserter(added),
                                   [](const ScriptChange& change) { return ScriptDifference{.deed = change.second}; });
            noteAdded(std::move(added), written);

            if (failed > 0)
            {
                note("When the player's force is lost, your copy fails {} that the original does not.",
                     counted(failed, "objective", "objectives"));
            }
        }

        /// <summary>
        /// Puts on the enemy's side the perimeter alarms on no side that watch for the player all the same: their map maker
        /// had a save write them as the enemy's, and changed their side in the script. That goes with the rest of the script's
        /// own then.
        /// </summary>
        /// <returns>Whether there is one that wasn't.</returns>
        bool setWatchers(const ScriptDifferences& differences)
        {
            const size_t before = _watching.size();

            for (const ScriptChange& change : differences.changed)
            {
                if (change.second->text != "if 1==0")
                {
                    continue;
                }

                for (EditorObject* const object : _map.objects)
                {
                    if (object->side == MCMapSide::Neutral &&
                        objectLibrary->linkClass(object->id) == OBJECT_CLASS_PERIMETER_ALARM &&
                        change.first->text.starts_with(
                            std::format("if inhotspot(player_force,place({}).", numberOf(*object))))
                    {
                        object->side = MCMapSide::Team2;
                        _watching.insert(object);
                    }
                }
            }

            return _watching.size() > before;
        }

        /// <summary>
        /// Leaves the buildings alone that a save's script does something with that the map's doesn't: all that the map's does
        /// with them goes into the own part.
        /// </summary>
        /// <returns>Whether there is one that wasn't.</returns>
        bool leaveBuildings(const std::set<std::string>& about)
        {
            std::set<const EditorObject*> found;
            std::ranges::copy_if(_map.objects, std::inserter(found, found.end()), [&](const EditorObject* object)
                                 { return about.contains(numberOf(*object)) && !_watching.contains(object); });

            // One that has a control goes with it.
            for (const ControlLink* const link : _map.controlLinks)
            {
                if (std::ranges::any_of(found, [link](const EditorObject* object) { return link->isLinked(*object); }))
                {
                    found.insert(_map.objectAt(link->cellCol, link->cellRow));
                }
            }

            const size_t before = _scripted.size();

            // In the map's order, for the note to name the same one each time.
            for (EditorObject* const object : _map.objects)
            {
                if (found.contains(object) && (hasPart(*object) ? !object->isLeftAlone : !object->salvage.empty()))
                {
                    object->isLeftAlone = hasPart(*object);
                    object->salvage.clear();
                    _scripted.push_back(object);
                }
            }

            return _scripted.size() > before;
        }

        /// <summary>Whether a save writes a row for <paramref name="object"/> for what it is.</summary>
        static bool hasPart(const EditorObject& object)
        {
            return isMissionStructure(objectIdClass(object.id)) ||
                   ControlLink::isControllerClass(objectLibrary->linkClass(object.id));
        }

        /// <summary>
        /// Leaves the objectives to the script for whose targets a save's does something that the map's doesn't: it shows the
        /// player the ground round a building to guard, and puts one to destroy on the enemy's side.
        /// </summary>
        /// <returns>Whether there is one.</returns>
        bool leaveTargets(const std::set<std::string>& about)
        {
            bool isAny = false;

            for (Objective*& objective : _map.objectives)
            {
                const auto isAbout = [&](Parameter* parameter)
                {
                    int32_t x = 0;
                    int32_t y = 0;

                    if (parameter == nullptr || !parameter->isSet() || !parameter->getPosition(&x, &y, _map))
                    {
                        return false;
                    }

                    const auto& target = static_cast<const TargetParameter&>(*parameter);
                    const EditorObject* const building = _map.objectCoveringCell(target.cellCol, target.cellRow);
                    return about.contains(std::format("at[{}]", placeOnGround(x, y))) ||
                           (building != nullptr && about.contains(numberOf(*building)));
                };

                if ((objective->type == OBJECTIVE_DESTROY_BUILDINGS || objective->type == OBJECTIVE_GUARD_BUILDINGS) &&
                    std::ranges::any_of(objective->parameters, isAbout))
                {
                    leave(objective);
                    isAny = true;
                }
            }

            return isAny;
        }

        /// <summary>The first cell of the tile of <paramref name="number"/>, a building's, a wall's or a bridge's.</summary>
        MCMapCell cellOf(int32_t number) const
        {
            const int32_t tile = (number - MCFirstStructurePartId) / MCStructurePartIdsPerTile;
            const int32_t blocksInRow = (std::max)((_map.maxRow + 1) / MAP_BLOCK_TILES, 1);
            const int32_t block = tile / MCMapBlockTiles;
            const int32_t vertex = tile % MCMapBlockTiles;
            const int32_t col = (block % blocksInRow) * MAP_BLOCK_TILES + vertex % MAP_BLOCK_TILES;
            const int32_t row = (block / blocksInRow) * MAP_BLOCK_TILES + vertex / MAP_BLOCK_TILES;
            return {.Col = col * MAP_CELLS_PER_TILE, .Row = row * MAP_CELLS_PER_TILE};
        }

        bool isTurret(int32_t number)
        {
            const EditorObject* const building = buildingSaid(std::to_string(number));
            return building != nullptr && objectIdClass(building->id) == OBJECT_CLASS_TURRET;
        }

        /// <summary>Whether <paramref name="number"/>, a building's, is neither one's on the map nor a wall's or bridge's.</summary>
        bool isGone(int32_t number)
        {
            if (number < MCFirstStructurePartId || number >= MCFirstTrainPartId)
            {
                return false;
            }

            const auto [found, isNew] = _gone.try_emplace(number, false);

            if (isNew)
            {
                const auto isIt = [&](const EditorObject* object) { return _map.objectPartId(*object) == number; };
                const MCMapCell cell = cellOf(number);
                const bool isWall = _map.isCellInGrid(cell.Col, cell.Row) &&
                                    _map.wallAtCell(cell.Col, cell.Row) != OVERLAY_NONE &&
                                    _map.wallPartId(cell.Col, cell.Row) == number;
                found->second = !isWall && std::ranges::none_of(_map.objects, isIt);
            }

            return found->second;
        }

        /// <summary>How a deed names <paramref name="building"/>, "#44680".</summary>
        std::string numberOf(const EditorObject& building) const
        {
            return std::format("#{}", _map.objectPartId(building));
        }

        /// <summary>The buildings and the places that a save's script does something with that the map's doesn't.</summary>
        static std::set<std::string> addedThings(const ScriptDifferences& differences)
        {
            std::set<std::string> things;

            for (const ScriptDifference& difference : differences.onlySecond)
            {
                addThings(*difference.deed, things);
            }

            for (const ScriptChange& change : differences.changed)
            {
                addThings(*change.second, things);
            }

            return things;
        }

        /// <summary>Adds what <paramref name="deed"/> names, "#44680" and "at[120,64]".</summary>
        static void addThings(const ScriptDeed& deed, std::set<std::string>& things)
        {
            constexpr std::string_view Place = "at[";
            const std::string& text = deed.text;

            for (size_t at = text.find('#'); at != std::string::npos; at = text.find('#', at + 1))
            {
                things.insert(text.substr(at, text.find_first_not_of("0123456789", at + 1) - at));
            }

            for (size_t at = text.find(Place); at != std::string::npos; at = text.find(Place, at + 1))
            {
                things.insert(text.substr(at, text.find(']', at) + 1 - at));
            }

            for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
            {
                std::ranges::for_each(*inside, [&things](const ScriptDeed& one) { addThings(one, things); });
            }
        }

        static void addDeedLines(const ScriptDeed& deed, std::set<size_t>& lines)
        {
            lines.insert(deed.line);

            for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
            {
                std::ranges::for_each(*inside, [&lines](const ScriptDeed& one) { addDeedLines(one, lines); });
            }
        }

        /// <summary>The numbers of the script a save writes of the mission.</summary>
        ScriptNumbers writtenNumbers() const
        {
            return {.building = [](int32_t number) { return number; },
                    .place = [this](int32_t x, int32_t y) { return placeOnGround(x, y); },
                    .objectives = _objectives,
                    .leftOut = {},
                    .primaries = _primaries,
                    .isPlayerAlone = _isPlayerAlone,
                    .groups = enemyGroups()};
        }

        /// <summary>
        /// Leaves the objectives to the script whose check does something in one of the two scripts that it doesn't in the
        /// other.
        /// </summary>
        bool leaveToScript(const std::vector<ScriptCheck>& checks, const ScriptOutline& own,
                           const std::set<size_t>& ownLines, const MissionScript& written, const ScriptOutline& saved,
                           const std::set<size_t>& savedLines)
        {
            const std::vector<ScriptCheck> savedChecks = written.checks();
            bool isAny = false;
            int32_t number = 0;

            for (Objective*& objective : _map.objectives)
            {
                const int32_t place = number++;

                if (objective->type == OBJECTIVE_BY_EVENTS ||
                    (!hasLine(own, checkOf(_script, checks, place), ownLines) &&
                     !hasLine(saved, checkOf(written, savedChecks, place), savedLines)))
                {
                    continue;
                }

                leave(objective);
                isAny = true;
            }

            return isAny;
        }

        /// <summary>
        /// Makes <paramref name="objective"/> one that the script decides. The flag of an area to move to goes with it, but for
        /// one that the mission has there.
        /// </summary>
        void leave(Objective*& objective)
        {
            std::unique_ptr<Objective> left = byScript();
            left->name = objective->name;
            left->primary = objective->primary;
            left->reward = objective->reward;
            // The script's own check of it goes by the same time.
            left->timeLimit = objective->timeLimit;
            const std::unique_ptr<Objective> gone(std::exchange(objective, left.release()));
            gone->release(_map);

            for (const MCMapCell& flag : _flags)
            {
                if (_map.areaFlagAt(flag.Col, flag.Row) == nullptr)
                {
                    _map.addAreaFlag(flag.Col, flag.Row);
                }
            }
        }

        /// <summary>Whether the statement of a pass that has <paramref name="check"/> has one of <paramref name="lines"/>.</summary>
        static bool hasLine(const ScriptOutline& script, const ScriptCheck* check, const std::set<size_t>& lines)
        {
            if (check == nullptr)
            {
                return false;
            }

            const MCOptionalRef<const ScriptStatement> statement =
                ScriptOutline::statementWith(script.passes(), check->line);
            const auto line = statement.has_value() ? lines.lower_bound(statement->get().first) : lines.end();
            return line != lines.end() && statement->get().has(*line);
        }

        /// <summary>
        /// Whether <paramref name="line"/> is of what every mission's script has around its own parts, which
        /// <paramref name="saved"/>, a save's, says the same.
        /// </summary>
        static bool isFrame(const ScriptOutline& script, const ScriptOutline& saved, size_t line)
        {
            // How the statements start.
            constexpr std::array<std::string_view, 4> Frame = {"return", "gametime=gettime",
                                                               "nextsecond=", "perimeterbreach=false"};

            for (const std::vector<ScriptStatement>* const part : {&script.start(), &script.passes()})
            {
                if (const auto statement = ScriptOutline::statementWith(*part, line); statement.has_value())
                {
                    const std::string& text = script.script().lines[statement->get().first].text;
                    const auto isSaid = [&](const ScriptStatement& one)
                    { return saved.script().lines[one.first].text == text; };
                    return std::ranges::any_of(Frame,
                                               [&text](std::string_view start) { return text.starts_with(start); }) &&
                           (std::ranges::any_of(saved.start(), isSaid) || std::ranges::any_of(saved.passes(), isSaid));
                }
            }

            // A declaration goes with what needs it; a function has things of its own.
            return !ScriptOutline::statementWith(script.functions(), line).has_value();
        }

        /// <summary>The words of some scripts and of the files that those include.</summary>
        struct ScriptsWords
        {
            std::set<std::string> words;
            /// <summary>Those that get a value, "gone = TRUE;".</summary>
            std::set<std::string> set;
            /// <summary>False when one of the files isn't there, or isn't where the missions' scripts are.</summary>
            bool isWhole = true;
        };

        ScriptsWords wordsOf(std::set<std::string> files, std::string_view folder) const
        {
            // Far past what all of a mission's units include.
            constexpr size_t MostFiles = 1000;
            ScriptsWords found;
            std::vector<std::string> left(files.begin(), files.end());

            while (!left.empty())
            {
                const std::string name = std::move(left.back());
                left.pop_back();
                const std::optional<std::string> text = gameTextOf(_read, folder, name, {});

                if (!text.has_value())
                {
                    found.isWhole = false;
                    continue;
                }

                const std::vector<std::string> words = scriptWords(lowerOf(withoutComments(*text)));
                found.words.insert(words.begin(), words.end());

                // "==" is two of them.
                for (size_t i = 1; i + 1 < words.size(); i++)
                {
                    if (words[i] == "=" && words[i + 1] != "=" &&
                        std::isalpha(static_cast<unsigned char>(words[i - 1][0])))
                    {
                        found.set.insert(words[i - 1]);
                    }
                }

                for (const std::string& file : MCAblIncludes(*text, folder))
                {
                    const std::string path = lowerOf(file);
                    const std::string included = path.starts_with(folder) ? path.substr(folder.size()) : std::string();
                    found.isWhole = found.isWhole && !included.empty() && files.size() < MostFiles;

                    if (!included.empty() && files.size() < MostFiles && files.insert(included).second)
                    {
                        left.push_back(included);
                    }
                }
            }

            return found;
        }

        /// <summary>The words of the units' own scripts, which may be names they share with the mission's.</summary>
        ScriptsWords unitScriptsWords() const
        {
            std::set<std::string> scripts;

            for (const EditorObject* const object : _map.movers)
            {
                if (const std::string& script = static_cast<const MoverObject*>(object)->script; !script.empty())
                {
                    scripts.insert(lowerOf(script) + std::string(SCRIPT_EXTENSION));
                }
            }

            return wordsOf(std::move(scripts), WARRIORS_FOLDER);
        }

        /// <summary>
        /// Whether no script of the mission's captures a building: neither its own, with the map maker's part of it, nor its
        /// units'.
        /// </summary>
        bool isPlayerAlone() const
        {
            constexpr std::array<std::string_view, 2> Captures = {"setcaptured", "ordercapture"};
            const auto captures = [&](const ScriptLine& line)
            {
                return std::ranges::any_of(Captures,
                                           [&line](std::string_view call) { return line.text.contains(call); });
            };

            const auto hasNone = [&Captures](const std::set<std::string>& words)
            {
                return std::ranges::none_of(Captures, [&words](std::string_view call)
                                            { return words.contains(std::string(call)); });
            };

            const ScriptsWords part =
                _script.ownPart.empty() ? ScriptsWords() : wordsOf({_script.ownPart}, MISSIONS_FOLDER);
            return part.isWhole && hasNone(part.words) && hasNone(_unitsWords) &&
                   std::ranges::none_of(_script.lines, captures);
        }

        /// <summary>
        /// The number that the mission's script had for the building or the unit <paramref name="name"/>, in small letters:
        /// one that its units' scripts know by its name, which the save has already, and so what it leaves hasn't.
        /// </summary>
        std::optional<double> numberNamed(const std::string& name,
                                          const std::function<std::optional<ScriptedUnit>(int32_t)>& unit)
        {
            if (!_unitsWords.contains(name))
            {
                return std::nullopt;
            }

            const auto isIt = [&name](const EditorObject* object) { return lowerOf(object->name) == name; };

            if (const auto building = std::ranges::find_if(_map.objects, isIt); building != _map.objects.end())
            {
                const int32_t number = _map.objectPartId(**building);
                return buildingSaid(std::to_string(number)) == *building ? std::optional<double>(number) : std::nullopt;
            }

            constexpr int32_t Sides = 3;

            for (int32_t number = MCFirstUnitPartId; number < MCFirstUnitPartId + Sides * MCUnitPartIdsPerCommander;
                 number++)
            {
                if (const std::optional<ScriptedUnit> found = unit(number); found.has_value() && isIt(found->unit))
                {
                    return number;
                }
            }

            return std::nullopt;
        }

        /// <summary>The number that <paramref name="name"/> stands for in a script, one of its constants.</summary>
        std::optional<ScriptValue> constantOf(const ScriptOutline& outline, const std::string& name)
        {
            readConstants();

            if (const auto known = _constants.find(name); known != _constants.end())
            {
                return known->second;
            }

            // "CLAN_STAR = CLAN_FIRST;"
            constexpr int32_t Deepest = 5;
            std::string said = name;

            for (int32_t depth = 0; depth < Deepest; depth++)
            {
                const MCOptionalRef<const ScriptName> found = outline.nameOf(said);

                if (!found.has_value() || !found->get().isConstant || !found->get().kind.starts_with('='))
                {
                    return std::nullopt;
                }

                said = found->get().kind.substr(1);

                if (const std::optional<ScriptValue> number = numberSaid(said); number.has_value())
                {
                    return number;
                }
            }

            return std::nullopt;
        }

        /// <summary>The number that all of <paramref name="said"/> is, with a point or without; none for anything else.</summary>
        static std::optional<ScriptValue> numberSaid(const std::string& said)
        {
            char* end = nullptr;
            const double number = std::strtod(said.c_str(), &end);
            return !said.empty() && end == said.c_str() + said.size()
                       ? std::optional(ScriptValue::ofNumber(number, said.contains('.')))
                       : std::nullopt;
        }

        /// <summary>Reads the game's own names, "CLAN_FORCE = 501;", once.</summary>
        void readConstants()
        {
            if (!_constants.empty())
            {
                return;
            }

            // The second are the units' scripts', which a mission's may include too.
            std::istringstream text(
                withoutComments(gameTextOf(_read, MISSIONS_FOLDER, "misconst", ".abi").value_or("") + "\n" +
                                gameTextOf(_read, WARRIORS_FOLDER, "oconst", ".abi").value_or("")));

            for (std::string line; std::getline(text, line);)
            {
                const size_t is = line.find('=');
                const size_t end = line.find(';');

                if (is == std::string::npos || end == std::string::npos || end < is)
                {
                    continue;
                }

                if (std::optional<ScriptValue> number =
                        numberSaid(std::string(trimmed(std::string_view(line).substr(is + 1, end - is - 1))));
                    number.has_value())
                {
                    _constants.emplace(lowerOf(trimmed(std::string_view(line).substr(0, is))), std::move(*number));
                }
            }

            _constants.emplace("", ScriptValue::ofNumber(0.0));
        }

        /// <summary>A building, wall or bridge as the script's number means it, called "#44680".</summary>
        std::optional<MCEventThing> thingNumbered(int32_t number)
        {
            if (isGone(number) || number < MCFirstStructurePartId || number >= MCFirstTrainPartId)
            {
                return std::nullopt;
            }

            if (const EditorObject* const building = buildingSaid(std::to_string(number)); building != nullptr)
            {
                return !isMarker(*building) ? std::optional(MCEventThing{.Name = std::format("#{}", number)})
                                            : std::nullopt;
            }

            return MCEventThing{.Cell = cellOf(number)};
        }

        /// <summary>Whether <paramref name="object"/> only marks a place, so that it has no name.</summary>
        static bool isMarker(const EditorObject& object)
        {
            return isAreaFlag(object.id) || MCIsPassedOverOnMap(objectFrame(object.id).fitId);
        }

        /// <summary>The x in map units where one railroad crosses the line of all places with <paramref name="y"/>.</summary>
        std::optional<double> railAcross(double y) const
        {
            constexpr int32_t Middle = 1;
            // One that crosses at an angle has two or three tiles there.
            constexpr double Widest = 384.0;
            double least = (std::numeric_limits<double>::max)();
            double most = std::numeric_limits<double>::lowest();

            for (int32_t row = 0; row < _map.maxCol; row++)
            {
                for (int32_t col = 0; col < _map.maxRow; col++)
                {
                    const EditorTile* const tile = std::as_const(_map).getTile(col, row);

                    if (tile == nullptr || tile->overlay == nullptr ||
                        std::ranges::none_of(tile->overlay->kinds, [](auto kind)
                                             { return kind == OVERLAY_RAILROAD || kind == OVERLAY_RAIL_BRIDGE; }))
                    {
                        continue;
                    }

                    constexpr double HalfTile = 64.0;
                    int32_t atX = 0;
                    int32_t atY = 0;
                    _map.cellToWorld(col * MAP_CELLS_PER_TILE + Middle, row * MAP_CELLS_PER_TILE + Middle, &atX, &atY);

                    if (std::abs(atY - y) <= HalfTile)
                    {
                        least = (std::min)(least, static_cast<double>(atX));
                        most = (std::max)(most, static_cast<double>(atX));
                    }
                }
            }

            return least <= most && most - least <= Widest ? std::optional((least + most) / 2.0) : std::nullopt;
        }

        /// <summary>What the script's numbers and names stand for.</summary>
        ScriptWorld worldOf(const ScriptOutline& outline)
        {
            const ScriptedThings things = scriptedThings();
            ScriptWorld world{
                .constant =
                    [this, &outline, unit = things.unit](const std::string& name)
                {
                    if (std::optional<ScriptValue> number = constantOf(outline, name); number.has_value())
                    {
                        return number;
                    }

                    const std::optional<double> number = numberNamed(name, unit);
                    return number.has_value() ? std::optional(ScriptValue::ofNumber(*number)) : std::nullopt;
                },
                .thing = [this](int32_t number) { return thingNumbered(number); },
                .unit =
                    [unit = things.unit](int32_t number)
                {
                    const std::optional<ScriptedUnit> found = unit(number);
                    return found.has_value() && !found->unit->name.empty() ? std::optional(found->unit->name)
                                                                           : std::nullopt;
                },
                .isAsleep =
                    [unit = things.unit](int32_t number)
                {
                    const std::optional<ScriptedUnit> found = unit(number);
                    return found.has_value() && !found->isAwake;
                },
                .isThere =
                    [unit = things.unit](int32_t number)
                {
                    const std::optional<ScriptedUnit> found = unit(number);
                    return found.has_value() && MCUnitExistsAtStart(found->unit->entryTime);
                },
                .isGate =
                    [this](int32_t number)
                {
                    const EditorObject* const building = buildingSaid(std::to_string(number));
                    return building != nullptr && objectIdClass(building->id) == OBJECT_CLASS_GATE;
                },
                .place = [this](double x, double y) { return eventPlaceAt(_map, x, y); },
                .isPastEveryCorner = [this](double x, double y, double within)
                { return isPastEveryCorner(_map, within, x, y); },
                .cellOf = [this](int32_t number) -> std::optional<MCMapCell>
                {
                    const EditorObject* const building = buildingSaid(std::to_string(number));
                    return building != nullptr ? MCMapCell{.Col = building->cellCol, .Row = building->cellRow}
                                               : cellOf(number);
                },
                .marker = [this](int32_t number) -> std::optional<MCEventThing>
                {
                    const EditorObject* const object = buildingSaid(std::to_string(number));
                    return object != nullptr && isMarker(*object)
                               ? std::optional(
                                     MCEventThing{.Cell = MCMapCell{.Col = object->cellCol, .Row = object->cellRow}})
                               : std::nullopt;
                },
                .railAcross = [this](double y) { return railAcross(y); },
                .part = [this](int32_t number) { return partNameOf(number); },
                .joining = [this](int32_t type) { return joiningOf(type); },
                .objectives = {},
                .unitsWords = _unitsWords,
                .unitsSet = _unitsSet,
                .trains = things.trains,
                .hasPerimeterAlarms = std::ranges::any_of(outline.script().lines, [](const ScriptLine& line)
                                                          { return line.text.contains("not perimeterbreach"); }),
                .hasTimeLimit = MCReadMission(MCMissionText(missionOf(_map))).Mission.TimeLimit > 0,
                .hasOneJoining =
                    std::ranges::count_if(_map.movers, [](const EditorObject* object)
                                          { return static_cast<const MoverObject&>(*object).joinsPlayer; }) == 1 &&
                    std::ranges::any_of(_map.movers,
                                        [](const EditorObject* object)
                                        {
                                            const auto& unit = static_cast<const MoverObject&>(*object);
                                            return unit.joinsPlayer && !MCUnitIsAwake(unit.entryTime);
                                        })};
            std::ranges::transform(
                _map.objectives, std::back_inserter(world.objectives), [](const Objective* objective)
                { return ScriptWorld::Objective{.isPrimary = objective->primary, .counts = objective->primary}; });

            for (const EditorObject* const object : _map.movers)
            {
                const auto& unit = static_cast<const MoverObject&>(*object);
                const auto force = static_cast<size_t>(forceOf(unit));
                world.strength[force]++;
                world.hasArrivals[force] = world.hasArrivals[force] || !MCUnitExistsAtStart(unit.entryTime);
                world.hasSleepers[force] = world.hasSleepers[force] || !MCUnitIsAwake(unit.entryTime);
            }

            return world;
        }

        static int32_t forceOf(const MoverObject& unit)
        {
            return unit.side == MCMapSide::Team2   ? MCEventForce::Second
                   : unit.side == MCMapSide::Third ? MCEventForce::Third
                                                   : MCEventForce::First;
        }

        /// <summary>The numbers that the script has for the units of the game's type <paramref name="type"/> that join the
        /// player.</summary>
        std::vector<int32_t> joiningOf(int32_t type)
        {
            std::vector<int32_t> found;

            for (const EditorObject* const object : _map.movers)
            {
                const auto& unit = static_cast<const MoverObject&>(*object);

                if (!unit.joinsPlayer || !unit.keptPlace.has_value() ||
                    static_cast<size_t>(unit.keptPlace->Role) >= _joining.size())
                {
                    continue;
                }

                const ObjectType& own = objectLibrary->moverGroups[objectIdGroup(unit.id)].types[objectIdType(unit.id)];

                if ((unit.body != 0 ? unit.body : gameTypeNumber(_database, own).value_or(0)) == type)
                {
                    found.push_back(MCUnitPartId(0, MCPlayersUnitGroup, unit.keptPlace->Role));
                }
            }

            std::ranges::sort(found);
            return found;
        }

        /// <summary>
        /// Gives the map events that do all that <paramref name="part"/>, an own part, would.
        /// </summary>
        /// <returns>Whether events can; else it gives the map none.</returns>
        bool putScriptRules(const ScriptOutline& outline, const std::string& part)
        {
            constexpr std::string_view Name = "part";
            const GameFileReader read = [&part](std::string_view path) -> std::optional<std::vector<uint8_t>>
            {
                return path.ends_with(".abl") ? std::optional(std::vector<uint8_t>(part.begin(), part.end()))
                                              : std::nullopt;
            };

            const MissionScript script(read, std::string(Name));
            const std::expected<std::vector<ScriptFunction>, std::string> functions = scriptFunctionsOf(script.lines);

            if (!functions.has_value())
            {
                return false;
            }

            const ScriptWorld world = worldOf(outline);
            std::expected<ScriptRules, std::string> rules = scriptRulesOf(*functions, world);

            if (!rules.has_value())
            {
                return false;
            }

            std::vector<std::pair<EditorObject*, std::string>> labels;

            for (const auto& [number, text] : rules->labels)
            {
                EditorObject* const building = buildingSaid(std::to_string(number));
                const std::optional<std::string> label = buildingLabelOf(std::to_string(text));

                if (building != nullptr && (!label.has_value() || !objectLibrary->hasLabel(building->id)))
                {
                    return false;
                }

                if (building != nullptr)
                {
                    labels.emplace_back(building, *label);
                }
            }

            _unnamed.clear();
            std::set<std::string> taken;
            std::ranges::transform(_map.events, std::inserter(taken, taken.end()), &MCMissionEvent::Name);
            std::expected<ScriptEvents, std::string> made = eventsOfRules(*rules, world, taken);

            if (!made.has_value() || !giveNames(rules->names))
            {
                return false;
            }

            const size_t count = made->events.size();
            _isByEvents = count > 0;

            if (!areNamesKept(made->events) || !putEvents(std::move(made->events)))
            {
                std::ranges::for_each(_unnamed, [](std::string* name) { name->clear(); });
                _isByEvents = false;
                return false;
            }

            if (count > 0)
            {
                note("Your copy does the work of the script with {}. You can find them in Mission > Events.",
                     counted(count, "event", "events"));
            }

            if (made->hasPartedTimers)
            {
                note("The script uses one timer for two things. In your copy, each of them has its own timer.");
            }

            for (const auto& [building, label] : labels)
            {
                building->label = label;
            }

            return true;
        }

        /// <summary>
        /// Whether a save's script has each switch and counter of <paramref name="events"/> that a unit's script knows by the
        /// name that it has there: some names a save has for things of its own.
        /// </summary>
        bool areNamesKept(const std::vector<MCMissionEvent>& events) const
        {
            const MCKeptNames names(events, {});
            constexpr std::array<MCEventAct, 2> Kinds = {MCEventAct::Switch, MCEventAct::Counter};
            return std::ranges::all_of(Kinds,
                                       [&](MCEventAct kind)
                                       {
                                           return std::ranges::all_of(MCKeptInEvents(events, kind),
                                                                      [&](const std::string& name)
                                                                      {
                                                                          return !_unitsWords.contains(lowerOf(name)) ||
                                                                                 lowerOf(names.Of(kind, name)) ==
                                                                                     lowerOf(name);
                                                                      });
                                       });
        }

        /// <summary>
        /// Gives buildings and units <paramref name="names"/>, by their numbers, as the units' scripts know them.
        /// </summary>
        /// <returns>Whether each could have its name; else it gives none.</returns>
        bool giveNames(const std::map<int32_t, std::string>& names)
        {
            const ScriptedThings things = scriptedThings();
            std::vector<std::pair<std::string*, std::string>> given;

            for (const auto& [number, name] : names)
            {
                EditorObject* building = nullptr;
                const std::optional<ScriptedUnit> unit = things.unit(number);
                std::string* own = nullptr;

                if (unit.has_value())
                {
                    own = &unit->unit->name;
                }
                else if (building = buildingSaid(std::to_string(number)); building != nullptr)
                {
                    own = &building->name;
                }

                if (own == nullptr || lowerOf(*own) == lowerOf(name))
                {
                    continue;
                }

                // Another name that something on the map goes by already.
                if (!own->empty() || !MCIsNameForScripts(name))
                {
                    return false;
                }

                given.emplace_back(own, name);
            }

            for (const auto& [own, name] : given)
            {
                *own = name;
                _unnamed.push_back(own);
            }

            return true;
        }

        /// <summary>
        /// Puts <paramref name="events"/>, whose buildings have numbers for names, on the map.
        /// </summary>
        /// <returns>Whether nothing is the matter with them; else it puts none there.</returns>
        bool putEvents(std::vector<MCMissionEvent> events)
        {
            std::map<std::string, std::string> names;
            const auto name = [&](MCEventThing& thing)
            {
                if (thing.Name.starts_with('#'))
                {
                    thing.Name = nameOfNumbered(thing.Name, names);
                }
            };

            const auto nameIn = [&name](const auto& self, std::vector<MCEventCondition>& asks) -> void
            {
                for (MCEventCondition& ask : asks)
                {
                    std::ranges::for_each(ask.Things, name);
                    self(self, ask.Among);
                }
            };

            for (MCMissionEvent& event : events)
            {
                nameIn(nameIn, event.When);
                nameIn(nameIn, event.OnlyIf);
                std::ranges::for_each(event.Do,
                                      [&name](MCEventAction& act) { std::ranges::for_each(act.Things, name); });

                if (const size_t end = event.Name.find(' '); event.Name.starts_with('#'))
                {
                    event.Name = nameOfNumbered(event.Name.substr(0, end), names) +
                                 (end != std::string::npos ? event.Name.substr(end) : std::string());
                }
            }

            const std::vector<MCMissionEvent> before = _map.events;

            if (!putInOrder(std::move(events)))
            {
                return false;
            }

            const std::vector<Objective*> byEvents = takeObjectives();
            const MCMissionReading reading = MCReadMission(MCMissionText(missionOf(_map)));

            if (reading.Mistakes.empty())
            {
                return true;
            }

            _map.events = before;
            std::ranges::for_each(byEvents, [](Objective* objective) { objective->isByScript = true; });
            return false;
        }

        /// <summary>
        /// Puts <paramref name="events"/> on the map before those it has: a pass brings units in and wakes them last. One
        /// that changes what one of <paramref name="events"/> asks, or sets the same, comes first if it does in the script.
        /// </summary>
        /// <returns>
        /// Whether each of those is before all of the script's lines that do so, or after; else it puts none.
        /// </returns>
        bool putInOrder(std::vector<MCMissionEvent> events)
        {
            std::vector<MCMissionEvent> firsts;
            std::vector<MCMissionEvent> lasts;

            for (const MCMissionEvent& own : _map.events)
            {
                const std::set<size_t> lines = linesWith(sharedWith(own, events));
                const auto found = _placeOf.find(own.Name);
                const auto [first, last] = found != _placeOf.end() ? found->second : std::pair<size_t, size_t>(0, 0);
                const bool isFirst = !lines.empty() && last < *lines.begin();

                if (!isFirst && !lines.empty() && first < *lines.rbegin())
                {
                    return false;
                }

                (isFirst ? firsts : lasts).push_back(own);
            }

            _map.events = std::move(firsts);
            std::ranges::move(events, std::back_inserter(_map.events));
            std::ranges::move(lasts, std::back_inserter(_map.events));
            return true;
        }

        /// <summary>
        /// The calls by which the script does what <paramref name="own"/>, one of its statements, and one of
        /// <paramref name="events"/> both have to do with: it brings in or wakes units that the other one wakes or brings in,
        /// or any where the other counts those with power or looks for some near a place, or sets a marker or a train's speed
        /// that the other sets too.
        /// </summary>
        std::set<std::string_view> sharedWith(const MCMissionEvent& own,
                                              const std::vector<MCMissionEvent>& events) const
        {
            const auto rouses = [](const MCEventAction& act)
            { return act.Act == MCEventAct::BringIn || act.Act == MCEventAct::Wake; };
            const auto asksFor = [](const auto& self, const std::vector<MCEventCondition>& asks, const auto& is) -> bool
            {
                return std::ranges::any_of(asks, [&](const MCEventCondition& ask)
                                           { return is(ask) || self(self, ask.Among, is); });
            };

            const auto isCount = [](const MCEventCondition& ask)
            { return ask.Ask == MCEventAsk::UnitsLeft && ask.IsAwake; };

            std::set<std::string_view> calls;

            for (const MCEventAction& mine : own.Do)
            {
                for (const MCMissionEvent& event : events)
                {
                    // One that sleeps is near nothing: a unit that is asked about, or one of a force that is.
                    const auto isNear = [this, &mine](const MCEventCondition& ask)
                    {
                        const auto isOfForce = [&ask, &mine](const EditorObject* const object)
                        {
                            const auto& unit = static_cast<const MoverObject&>(*object);
                            return std::ranges::contains(mine.Units, unit.name) &&
                                   (forceOf(unit) == ask.Force || unit.joinsPlayer);
                        };

                        return ask.Ask == MCEventAsk::Near &&
                               (ask.Force.has_value()
                                    ? std::ranges::any_of(_map.movers, isOfForce)
                                    : !ask.IsAnyState &&
                                          std::ranges::any_of(ask.Units, [&mine](const std::string& unit)
                                                              { return std::ranges::contains(mine.Units, unit); }));
                    };

                    if (rouses(mine) &&
                        (asksFor(asksFor, event.When, isCount) || asksFor(asksFor, event.OnlyIf, isCount)))
                    {
                        calls.emplace("numinactive");
                    }

                    if (rouses(mine) &&
                        (asksFor(asksFor, event.When, isNear) || asksFor(asksFor, event.OnlyIf, isNear)))
                    {
                        calls.insert({"distancetoobject", "distancetoposition", "inarea", "inhotspot", "iswithinarea"});
                    }

                    for (const MCEventAction& theirs : event.Do)
                    {
                        const bool isSameKind = mine.Act == theirs.Act;
                        const auto isTheirs = [&theirs](const std::string& unit)
                        { return std::ranges::contains(theirs.Units, unit); };

                        // To wake one twice is to wake it once.
                        if (rouses(mine) && rouses(theirs) && !(isSameKind && mine.IsSilent == theirs.IsSilent) &&
                            std::ranges::any_of(mine.Units, isTheirs))
                        {
                            calls.insert({"objectcreate", "setobjectactive"});
                        }

                        if (isSameKind && mine.Act == MCEventAct::Marker && mine.Number == theirs.Number)
                        {
                            calls.emplace("setobjectivepos");
                        }

                        if (isSameKind && mine.Act == MCEventAct::TrainSpeed && mine.Train == theirs.Train)
                        {
                            calls.emplace("train");
                        }
                    }
                }
            }

            return calls;
        }

        /// <summary>
        /// The lines of a pass, among those that events stand for, that have one of <paramref name="calls"/>; all, where none
        /// has: the script does it in a function then.
        /// </summary>
        std::set<size_t> linesWith(const std::set<std::string_view>& calls) const
        {
            std::set<size_t> all;
            std::set<size_t> found;

            for (const auto& [line, text] : _leftOfPass)
            {
                all.insert(line);

                if (std::ranges::any_of(calls, [&text](std::string_view call) { return text.contains(call); }))
                {
                    found.insert(line);
                }
            }

            return calls.empty() ? std::set<size_t>() : found.empty() ? all : found;
        }

        /// <summary>Has the objectives that the script decided be the events'.</summary>
        std::vector<Objective*> takeObjectives()
        {
            std::vector<Objective*> taken;
            std::ranges::copy_if(_map.objectives, std::back_inserter(taken), &Objective::isByScript);
            std::ranges::for_each(taken, [](Objective* objective) { objective->isByScript = false; });
            return taken;
        }

        /// <summary>The name of the building "#44680", which gets one.</summary>
        std::string nameOfNumbered(const std::string& number, std::map<std::string, std::string>& names)
        {
            const auto [found, isNew] = names.try_emplace(number);

            if (isNew)
            {
                EditorObject& building = *buildingSaid(number.substr(1));

                if (building.name.empty())
                {
                    _unnamed.push_back(&building.name);
                }

                found->second = nameBuilding(_map, building, {});
            }

            return found->second;
        }

        /// <summary>
        /// <paramref name="part"/> for the copy: a building by the number that the copy has for it, which counts those on one
        /// tile in another order than some maps do, and a unit that comes in asleep put to sleep, which a save has awake.
        /// </summary>
        std::string asInCopy(const std::string& part, const ScriptOutline& outline)
        {
            constexpr std::string_view Digits = "0123456789";
            const ScriptedThings things = scriptedThings();
            std::string text;

            for (size_t at = 0; at < part.size();)
            {
                const size_t end = (std::min)(part.find('\n', at), part.size() - 1) + 1;
                std::string line = part.substr(at, end - at);
                at = end;

                for (size_t digit = line.find_first_of(Digits); digit != std::string::npos;)
                {
                    const size_t after = (std::min)(line.find_first_not_of(Digits, digit), line.size());
                    const bool isAlone = (digit == 0 || (!isNameLetter(line[digit - 1]) && line[digit - 1] != '.')) &&
                                         (after == line.size() || (!isNameLetter(line[after]) && line[after] != '.'));
                    const std::string said = line.substr(digit, after - digit);
                    const std::optional<int32_t> number = isAlone ? wholeNumberOf(said) : std::nullopt;
                    const EditorObject* const building =
                        number.value_or(0) >= MCFirstStructurePartId ? buildingSaid(said) : nullptr;
                    const std::string own = building != nullptr ? std::to_string(_map.objectPartId(*building)) : said;
                    line.replace(digit, said.size(), own);
                    digit = line.find_first_of(Digits, digit + own.size());
                }

                text += withSleepers(std::move(line), outline, things);
            }

            return withForcesDead(std::move(text));
        }

        /// <summary>
        /// <paramref name="line"/> of the own part, which puts each unit that comes in asleep to sleep once it brings it in.
        /// </summary>
        std::string withSleepers(std::string line, const ScriptOutline& outline, const ScriptedThings& things)
        {
            constexpr std::string_view Creates = "objectcreate";
            constexpr std::string_view Blanks = " \t";

            for (size_t at = lowerOf(line).find(Creates); at != std::string::npos; at = lowerOf(line).find(Creates, at))
            {
                at += Creates.size();
                const size_t open = line.find_first_not_of(Blanks, at);
                const size_t end = line.find(';', at);
                const size_t close = end != std::string::npos ? line.rfind(')', end) : end;
                // It goes on in the next line.
                const bool isOpen = end == std::string::npos && !line.substr(0, at).contains("//");

                if (!isOpen && (close == std::string::npos || open >= close || line[open] != '('))
                {
                    continue;
                }

                std::string who =
                    isOpen ? std::string(trimmed(line)) : lowerOf(line.substr(open + 1, close - open - 1));
                std::erase_if(who, [&](char letter) { return !isOpen && Blanks.contains(letter); });
                const MCOptionalRef<const ScriptName> named = outline.nameOf(who);
                const std::optional<int32_t> number =
                    unitNumberOf(named.has_value() && named->get().isConstant ? named->get().kind.substr(1) : who);
                const std::optional<ScriptedUnit> unit = number.has_value() ? things.unit(*number) : std::nullopt;

                if (unit.has_value() && !unit->isAwake)
                {
                    line.insert(end + 1, std::format(" setObjectActive({}, FALSE);", who));
                }
                else if (const std::vector<int32_t> units = MCUnitPartIds(_slots, _map.isMatchMap());
                         !number.has_value() && std::ranges::any_of(units,
                                                                    [&things](int32_t part)
                                                                    {
                                                                        const auto one = things.unit(part);
                                                                        return one.has_value() && !one->isAwake;
                                                                    }))
                {
                    note("The editor cannot tell which unit the script brings in with \"{}\". If that unit has no "
                         "power in "
                         "the original, it has power in your copy.",
                         who);
                }
            }

            return line;
        }

        /// <summary>
        /// Has the own part <paramref name="part"/> find out whether a force is dead before it asks: a save does so after it,
        /// and 1998's scripts before the lines that a map maker adds.
        /// </summary>
        static std::string withForcesDead(std::string part)
        {
            constexpr std::string_view Pass = "function OwnPass;";
            constexpr std::string_view Code = "     code\n";
            constexpr std::array<std::pair<std::string_view, std::string_view>, 3> Forces = {
                {{"PLAYER_FORCE", "PlayerForceDead"},
                 {"CLAN_FORCE", "ClanForceDead"},
                 {"ALLIED_FORCE", "AlliedForceDead"}}};
            const std::vector<std::string> words = scriptWords(lowerOf(part));
            const size_t pass = part.find(Pass);
            const size_t code = pass != std::string::npos ? part.find(Code, pass) : pass;
            std::string finds;

            for (const auto& [force, dead] : Forces)
            {
                if (std::ranges::contains(words, lowerOf(dead)))
                {
                    finds += std::format(
                        "          if (isDeadorFled({})) then\n               {} = TRUE;\n          endif;\n", force,
                        dead);
                }
            }

            if (code != std::string::npos)
            {
                part.insert(code + Code.size(), finds);
            }

            return part;
        }

        /// <summary>
        /// Makes the own part, if the map's script can run with it. Nothing is lost then: the notes say what the editor shows as
        /// the script's. A script that has one of its map maker's already keeps that as it is.
        /// </summary>
        void keepOwnPart(const ScriptOutline& outline, const ScriptOutline& copy, const ScriptToCarry& carry)
        {
            CarriedPart carried =
                carriedPart(outline, copy, carry,
                            std::format("From {}{}", _script.files.front(),
                                        _map.missionText.title.IsEmpty()
                                            ? std::string()
                                            : std::format(", {}", _map.missionText.title.GetString())));

            if (!carried.isWhole)
            {
                note("A part of the script needs another part that the editor cannot copy. Your copy cannot do all "
                     "that the "
                     "original does.");
                _result.IsScriptLost = true;
            }

            // Of a unit's script that isn't there nobody knows what it shares with the mission's.
            if (_script.ownPart.empty() && _isUnitsWhole && carried.isWhole && carried.text.has_value() &&
                putScriptRules(outline, *carried.text))
            {
                return;
            }

            if (carried.text.has_value())
            {
                carried.text = asInCopy(*carried.text, outline);
            }

            const std::optional<std::vector<uint8_t>> theirs =
                _script.ownPart.empty() ? std::nullopt : _read(std::string(MISSIONS_FOLDER) + _script.ownPart);
            std::optional<std::string> part =
                theirs.has_value() ? std::optional(std::string(theirs->begin(), theirs->end())) : carried.text;

            if (!part.has_value())
            {
                return;
            }

            const ScriptLook look = scriptMistakeWith(_map, *part, _finished.Mission.c_str());

            if (look.unchecked.has_value())
            {
                note("{}", *look.unchecked);
            }

            if (theirs.has_value())
            {
                const bool hasMore = carried.text.has_value() && !carry.lines.empty();
                const std::vector<std::string> theirWords = scriptWords(lowerOf(*part));
                std::vector<std::string> undeclared;

                for (const std::string& name : carry.used)
                {
                    if (const ScriptName& own = *outline.nameOf(name);
                        (!copy.declaresSame(own) || copy.hides(own)) && !std::ranges::contains(theirWords, name))
                    {
                        undeclared.push_back(own.said);
                    }
                }

                if (!undeclared.empty())
                {
                    const std::string_view them = undeclared.size() == 1 ? "it" : "them";
                    note("The script has a file of its map maker's, {}. Your copy keeps that file as it is. "
                         "The scripts of the units use {} that this file does not have. The first is {}. "
                         "Declare {} in that file, and open the mission again.",
                         _script.ownPart, counted(undeclared.size(), "variable", "variables"),
                         inQuotes(undeclared.front()), them);
                }

                if (hasMore)
                {
                    const ScriptLine& first = _script.lines[*carry.lines.begin()];
                    note(
                        "The script has a file of its map maker's, {}. Your copy keeps that file, so the editor cannot "
                        "put {} of the script in it. Your copy will not have them. The first is {}: {}.",
                        _script.ownPart, counted(carry.lines.size(), "more line", "more lines"), _script.placeOf(first),
                        inQuotes(first.said));
                }

                if (look.mistake.has_value())
                {
                    note("The file {} does not work with the script of your copy: {}", _script.ownPart, *look.mistake);
                }

                _isPartLeftOut = hasMore;
                _result.IsScriptLost =
                    _result.IsScriptLost || hasMore || !undeclared.empty() || look.mistake.has_value();
                _result.OwnPart = std::move(part);
                return;
            }

            if (look.mistake.has_value())
            {
                note("The editor cannot keep the parts of the script that it has no settings for: {}", *look.mistake);
                _isPartLeftOut = true;
                _result.IsScriptLost = true;
                return;
            }

            note("The script does things that the editor has no settings for. Your copy keeps them, word for word, "
                 "in a script file of its own: the name of your map, and {}.",
                 OWN_SCRIPT_SUFFIX);
            _result.OwnPart = std::move(part);
        }

        /// <summary>The words of the units' own scripts (<see cref="unitScriptsWords"/>).</summary>
        std::set<std::string> _unitsWords;
        /// <summary>Whether all of those scripts could be read.</summary>
        bool _isUnitsWhole = true;
        std::set<std::string> _unitsSet;
        /// <summary>The names that things had none of before the script's events needed them.</summary>
        std::vector<std::string*> _unnamed;
        /// <summary>Whether events of the map's do what the script's own part did.</summary>
        bool _isByEvents = false;
        /// <summary>
        /// The first lines in the script of the first and the last statement each event that needed no translation is for.
        /// </summary>
        std::map<std::string, std::pair<size_t, size_t>> _placeOf;
        /// <summary>
        /// The lines of a pass that were left for the own part, which translated events stand for, in small letters.
        /// </summary>
        std::map<size_t, std::string> _leftOfPass;
        /// <summary>Whether whose a captured building is goes without saying (ScriptNumbers::isPlayerAlone).</summary>
        bool _isPlayerAlone = true;
        /// <summary>Whether the copy can't have what the script does that the editor has no settings for.</summary>
        bool _isPartLeftOut = false;
        /// <summary>Whether the copy doesn't have a check of the script that ends the pass.</summary>
        bool _isReturnLeftOut = false;
        /// <summary>The buildings the script does more with than a save's would.</summary>
        std::vector<EditorObject*> _scripted;
        /// <summary>The perimeter alarms that the script puts on another side than the one they watch for.</summary>
        std::set<const EditorObject*> _watching;
        /// <summary>The game's own names for numbers, in small letters (<see cref="readConstants"/>).</summary>
        std::map<std::string, ScriptValue> _constants;
        /// <summary>By a building's number in the script, whether it is nothing's (<see cref="isGone"/>).</summary>
        std::map<int32_t, bool> _gone;
        /// <summary>The parts that are cars of trains.</summary>
        std::set<int32_t> _trainParts;
        /// <summary>How many units join the player so far.</summary>
        std::vector<int32_t> _joining;
        /// The one of them whose place each stands in.
        std::vector<size_t> _joiningPlaces;
        /// <summary>Where the mission's Extraction Markers are.</summary>
        std::vector<MCMapCell> _flags;
        /// <summary>By their objectives' numbers, from 0, the markers that a save would have elsewhere.</summary>
        std::map<int32_t, MCMapCell> _movedMarkers;
    };
}

MissionReadBack readSoloMission(SingleMap& map, DaoDatabase& database, const FinishedMap& finished,
                                const GameFileReader& read, std::string_view fit)
{
    return SoloReader(map, database, finished, read, fit).run();
}
