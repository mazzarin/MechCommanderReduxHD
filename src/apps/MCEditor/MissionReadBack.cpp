#include "stdafx.h"
#include "MissionReadBack.h"

#include <expected>
#include <format>
#include <functional>
#include <numeric>
#include <set>
#include <span>
#include <sstream>

#include "DaoDatabase.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "MissionReader.h"
#include "MissionScriptMeaning.h"
#include "MissionScriptText.h"
#include "MissionWriteBack.h"
#include "MoverObject.h"
#include "MultiMap.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "UnitBrain.h"
#include "lib/MCLz.h"
#include "platform/MCWindows1252.h"

namespace
{
    /// <summary>A room file's packets, unpacked; those of a kind the game's have none of are empty.</summary>
    std::vector<std::string> packetsOf(const std::vector<uint8_t>& bytes)
    {
        // Its magic number and its first packet's place, then each packet's: how it is stored in the top three bits.
        constexpr size_t NumberSize = sizeof(uint32_t);
        constexpr size_t HeaderSize = 2 * NumberSize;
        // A solo mission's save has one for each unit of the player's with equipment of its own.
        constexpr size_t MostPackets = 256;
        constexpr uint32_t KindShift = 29;
        constexpr uint32_t PlaceMask = (1u << KindShift) - 1;
        constexpr uint32_t Raw = 0;
        constexpr uint32_t Packed = 2;
        // LZDecomp's limits: a code has nine bits or more, and gives a string of its 4096 at most, and one letter.
        constexpr size_t MostPacked = 16 * 1024;
        constexpr size_t MostPackedInAll = 16 * MostPacked;
        constexpr size_t MostOfACode = (1u << 12) + 1;
        std::vector<std::string> packets;
        size_t packed = 0;

        const auto numberAt = [&bytes](size_t at)
        {
            uint32_t number = 0;
            std::memcpy(&number, bytes.data() + at, sizeof(number));
            return number;
        };

        if (bytes.size() < HeaderSize)
        {
            return packets;
        }

        const size_t first = numberAt(NumberSize);

        if (first <= HeaderSize || first > bytes.size() || first > HeaderSize + MostPackets * NumberSize)
        {
            return packets;
        }

        for (size_t entry = HeaderSize; entry + NumberSize <= first; entry += NumberSize)
        {
            const uint32_t place = numberAt(entry);
            const size_t start = place & PlaceMask;
            const size_t next =
                entry + 2 * NumberSize <= first ? numberAt(entry + NumberSize) & PlaceMask : bytes.size();
            const size_t end = (std::min)(next, bytes.size());
            std::string& packet = packets.emplace_back();

            if (start >= end)
            {
                continue;
            }

            if (place >> KindShift == Raw)
            {
                packet.assign(bytes.begin() + static_cast<ptrdiff_t>(start),
                              bytes.begin() + static_cast<ptrdiff_t>(end));
            }
            else if (place >> KindShift == Packed && end - start > NumberSize && end - start <= MostPacked &&
                     packed + (end - start) <= MostPackedInAll)
            {
                packed += end - start;
                // Its size unpacked, then its data.
                const size_t size = end - start - NumberSize;
                std::vector<uint8_t> unpacked(size * MostOfACode);
                const int32_t length = LZDecomp(unpacked, std::span(bytes).subspan(start + NumberSize, size));
                packet.assign(unpacked.begin(), unpacked.begin() + length);
            }
        }

        return packets;
    }

    /// <summary>What the .fit of the mission <paramref name="name"/> says of its files; none without one that reads.</summary>
    std::optional<FinishedMap> finishedMission(const std::string& name, const GameFileReader& read)
    {
        const std::optional<std::string> fit = gameTextOf(read, MISSIONS_FOLDER, name, FIT_EXTENSION);

        if (!fit.has_value())
        {
            return std::nullopt;
        }

        const FitText settings(*fit);
        FinishedMap finished{.RoomFile = {},
                             .Mission = name,
                             .Terrain = settings.find("TerrainSystem", "TerrainFileName").value_or(name),
                             .Title = {},
                             .Script = scriptOf(settings, name)};

        // The mission is read without a script that has no file's name, which is said then.
        if (!isFileName(finished.Script))
        {
            finished.Script = name;
        }

        return isFileName(finished.Terrain) ? std::optional(std::move(finished)) : std::nullopt;
    }

    /// <summary>Reads a finished match map's mission.</summary>
    class MatchReader : public MissionReader
    {
    public:
        MatchReader(MultiMap& map, DaoDatabase& database, const FinishedMap& finished, const GameFileReader& read,
                    std::string_view fit)
            : MissionReader(map, database, finished, read, fit), _match(map)
        {
        }

        MissionReadBack run()
        {
            putMission(_map, settings());
            readTexts();

            noteUnreadFiles();

            findNumbersByCell();
            readBuildings();
            readLabels();
            const std::vector<ScriptCheck> checks = _script.checks();
            readStations(checks);
            placeBuildings();
            readUnits();
            readObjectives(checks);
            _result.Mission = missionOf(_map);
            checkKept();
            checkWritten();

            _result.IsScriptLost = _result.IsScriptLost || !_script.missing.empty() || _script.hasMoreFiles ||
                                   _script.hasMoreLines || !_ownBrains.empty();

            if (_notesLeftOut > 0)
            {
                _result.Notes.push_back(std::format("There are {} more differences.", _notesLeftOut));
            }

            return std::move(_result);
        }

    private:
        MCMissionTeam teamOf(const TeamWords& words, const FitText& room, size_t team)
        {
            const std::string name(sideName(words.side));
            const auto strikes = [&](std::string_view key, std::string_view what)
            {
                return limited(_fit.whole(words.artilleryBlock, key), 0, MCMissionLimit::Strikes,
                               std::format("The number of {}'s {}", name, what));
            };

            MCMissionTeam read;
            // A room without a team's own has one number for both, as the game reads it (MCReadMapPoints).
            const int32_t both = room.whole(POINTS_BLOCK, "numPoints", read.ResourcePoints);
            read.ResourcePoints = limited(room.whole(POINTS_BLOCK, MCTeamPointsKeys[team], both), 0,
                                          MCMissionLimit::ResourcePoints, std::format("{}'s resource points", name));
            read.DropWeight = limited(_fit.whole(CAMPAIGN_BLOCK, "MaxTonnage", read.DropWeight),
                                      MCMissionLimit::DropWeightLeast, MCMissionLimit::DropWeight, "The drop weight");
            read.SmallArtillery = strikes("NumSmallStrikes", "small artillery strikes");
            read.LargeArtillery = strikes("NumLargeStrikes", "large artillery strikes");
            read.SensorProbes = strikes("NumSensorStrikes", "sensor probes");

            if (_fit.whole(words.artilleryBlock, "NumCameraStrikes") != 0)
            {
                note("{} has camera drones. Your copy will not have them.", name);
            }

            return read;
        }

        /// <summary>The mission's settings and drop zones; the rest is put on the map from the script.</summary>
        MCMissionSource settings()
        {
            MCMissionSource mission;
            const std::vector<std::string> packets = savePacketsOf(_read, _finished.RoomFile);
            const std::string roomText = packets.empty() ? std::string() : packets.front();
            const FitText room(roomText);

            if (roomText.empty())
            {
                note("The map has no room file ({}). Its description, resource points and match options are the "
                     "editor's standard ones.",
                     inQuotes(_finished.RoomFile));
            }

            if (room.find("Side0Units", "Slot0UnitProfile").has_value() ||
                room.find("Side1Units", "Slot0UnitProfile").has_value())
            {
                note("The map gives the players their own 'Mechs. Your copy will not have them.");
            }

            for (size_t team = 0; team < TEAMS; team++)
            {
                mission.Teams[team] = teamOf(TEAM_WORDS[team], room, team);
            }

            readTimeLimit(mission, room);
            readEnvironment(mission);
            mission.ThirdSide = MCWindows1252::Utf8Of(
                MCThirdSideNameOf(_fit.find(TEAMS_BLOCK, MCThirdSideKey).value_or(mission.ThirdSide)));

            if (const std::optional<std::string> ally = _fit.find(TEAMS_BLOCK, MCThirdSideAllyKey); ally.has_value())
            {
                const auto team = std::ranges::find(MCThirdSideAllies, *ally);
                mission.ThirdSideFights =
                    team != MCThirdSideAllies.end() ? static_cast<int32_t>(team - MCThirdSideAllies.begin()) + 1 : 0;
            }

            mission.MatchOptions = MCMapOptionsOfPacket(roomText);

            if (packets.size() > DESCRIPTION_PACKET)
            {
                std::string description = packets[DESCRIPTION_PACKET];
                std::erase_if(description, [](char letter) { return letter == '\r' || letter == '\0'; });
                mission.Description = MCWindows1252::Utf8Of(
                    cut(std::move(description), MCMissionLimit::Description, "The map's description"));
            }

            readFlags(mission);
            readDropZones(mission, TEAMS);
            return mission;
        }

        void readTimeLimit(MCMissionSource& mission, const FitText& room)
        {
            const int32_t inRoom = room.whole(MULTIPLAYER_BLOCK, MCMissionTimeKey);
            const int32_t limit = _fit.whole(OBJECTIVES_BLOCK, "TimeLeft", inRoom);

            // A room file gives a mission without a time limit none, 0.
            if (inRoom > 0 && (std::max)(limit, 0) != inRoom)
            {
                note("The room says a time limit of {} seconds, and the mission has {}.", inRoom, limit);
            }

            if (limit > 0)
            {
                mission.TimeLimit = timeKept(limit, MCMissionLimit::TimeLimitMinutesLeast, "The time limit");
            }
        }

        /// <summary>The briefings, straight onto the map.</summary>
        void readTexts()
        {
            readBriefing(_match.missionText, TEAM_WORDS[0].briefingKey, sideName(TEAM_WORDS[0].side));
            readBriefing(_match.clanText, TEAM_WORDS[1].briefingKey, sideName(TEAM_WORDS[1].side));
        }

        /// <summary>Whether <paramref name="checks"/> only send a message: "sendMessage(3,0); handleMessage;".</summary>
        bool onlyDecide(const MissionScript& script, const std::vector<ScriptCheck>& checks) const override
        {
            return std::ranges::all_of(checks,
                                       [&script](const ScriptCheck& check)
                                       {
                                           const std::string& text = script.lines[check.line].text;
                                           return text == "handlemessage" ||
                                                  partsOf(text, "sendmessage(?,0)").has_value();
                                       });
        }

        /// <summary>
        /// What the messages of <paramref name="sends"/> make of objective <paramref name="objective"/>:
        /// "SetObjectiveStatus(0,FAILED);" in one's case of handleMessage.
        /// </summary>
        Outcome outcomeOf(const std::vector<ScriptCheck>& sends, int32_t objective) const override
        {
            const std::vector<ScriptLine>& lines = _script.lines;
            const std::string decides = std::format("setobjectivestatus({},", objective);
            const auto messages = std::ranges::find(lines, "function handlemessage", &ScriptLine::text);
            Outcome outcome = Outcome::Unsaid;

            for (const ScriptCheck& send : sends)
            {
                const auto code = partsOf(lines[send.line].text, "sendmessage(?,0)");
                const auto start = code.has_value()
                                       ? std::ranges::find(messages, lines.end(),
                                                           std::format("case {}:", code->front()), &ScriptLine::text)
                                       : lines.end();
                const auto end = std::ranges::find(start, lines.end(), "endcase", &ScriptLine::text);

                for (const ScriptLine& line : std::ranges::subrange(start, end))
                {
                    if (line.text.starts_with(decides))
                    {
                        const Outcome said = line.text == decides + "success)"  ? Outcome::Won
                                             : line.text == decides + "failed)" ? Outcome::Lost
                                                                                : Outcome::Unknown;
                        outcome = outcome == Outcome::Unsaid || outcome == said ? said : Outcome::Unknown;
                    }
                }
            }

            return outcome;
        }

        /// <summary>
        /// Puts the mission on the map again as its text says it, which is all of it that is kept, and has the map editor's own
        /// writer write that: what its script does and the map's doesn't, and the other way round, is noted.
        /// </summary>
        void checkWritten()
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
            const std::array<bool, TEAMS> isWithout = {_result.Mission.Objectives[0].empty(),
                                                       _result.Mission.Objectives[1].empty()};
            const std::expected<WrittenMission, std::string> written = writeWithObjectives(isWithout);

            if (!written.has_value())
            {
                note("The editor cannot compare your copy with the original: {}.", written.error());
                _result.IsScriptLost = true;
                return;
            }

            const GameFileReader read = written->reader();
            const MissionScript script(read, WrittenMission::NAME);
            compareScripts(script, isWithout);
        }

        /// <summary>
        /// The files a save writes. A team without an objective, as <paramref name="isWithout"/> says, has one while they are
        /// written, without which nothing is.
        /// </summary>
        std::expected<WrittenMission, std::string> writeWithObjectives(const std::array<bool, TEAMS>& isWithout)
        {
            // They go again whatever happens.
            struct Added
            {
                explicit Added(EditorMap& ofMap) : map(ofMap) {}
                ~Added()
                {
                    std::ranges::for_each(objectives, [this](Objective* objective) { map.removeObjective(objective); });
                }

                Added(const Added&) = delete;
                Added& operator=(const Added&) = delete;

                EditorMap& map;
                std::vector<Objective*> objectives;
            } added(_map);

            for (size_t team = 0; team < TEAMS; team++)
            {
                if (isWithout[team])
                {
                    auto objective = std::make_unique<Objective>(static_cast<int32_t>(MCObjectiveKind::DestroyAll));
                    objective->side = TEAM_WORDS[team].side;
                    objective->primary = true;
                    added.objectives.push_back(objective.get());
                    // They are numbered in the list's order, team 1's first.
                    _map.objectives.insert(team == 0 ? _map.objectives.begin() : _map.objectives.end(),
                                           objective.release());
                }
            }

            return writeMissionBack(_map);
        }

        /// <summary>
        /// Notes what the map's script does that <paramref name="written"/>, a save's, doesn't, and the other way round.
        /// </summary>
        void compareScripts(const MissionScript& written, const std::array<bool, TEAMS>& isWithout)
        {
            // One that isn't there has its note.
            if (_script.files.empty())
            {
                return;
            }

            noteOwnCalls();
            const ScriptMeaning own(_script, withLeftOut(ownNumbers(), _script));
            const ScriptMeaning saved(written, withLeftOut(writtenNumbers(isWithout), written));

            if (!own.isWhole() || !saved.isWhole())
            {
                note("The script is too large to compare with your copy.");
                _result.IsScriptLost = true;
                return;
            }

            if (own.hasOldCounts())
            {
                note("In the original, each team wins by the number of the other team's primary objectives, {} and {}. "
                     "In your copy, each team wins by its own.",
                     _primaries[1], _primaries[0]);
            }

            const ScriptDifferences differences = scriptDifferences(own.parts(), saved.parts());
            noteOwnLines(differences.onlyFirst);
            noteChanged(differences.changed, written);
            noteMoved(differences.moved);
            noteAdded(differences.onlySecond, written);
        }

        /// <summary>The numbers of the script a save writes of the mission, team 1's objectives first.</summary>
        ScriptNumbers writtenNumbers(const std::array<bool, TEAMS>& isWithout) const
        {
            ScriptNumbers numbers{.building = [](int32_t number) { return number; },
                                  .place = [this](int32_t x, int32_t y) { return placeOnGround(x, y); },
                                  .objectives = {},
                                  .primaries = {}};

            for (size_t team = 0; team < TEAMS; team++)
            {
                const std::vector<MCMissionObjective>& objectives = _result.Mission.Objectives[team];

                for (size_t objective = 0; objective < objectives.size(); objective++)
                {
                    numbers.objectives.push_back(objectiveName(team, objective));
                    numbers.primaries[team] += objectives[objective].Primary ? 1 : 0;
                }

                if (isWithout[team])
                {
                    numbers.objectives.emplace_back();
                    numbers.primaries[team]++;
                }
            }

            return numbers;
        }

        /// <summary>The room file's packet with the map's description.</summary>
        static constexpr size_t DESCRIPTION_PACKET = 1;

        MultiMap& _match;
    };
}

std::vector<std::string> savePacketsOf(const GameFileReader& read, std::string_view file)
{
    const std::optional<std::vector<uint8_t>> bytes = file.empty() ? std::nullopt : read(file);
    return bytes.has_value() ? packetsOf(*bytes) : std::vector<std::string>();
}

std::optional<FinishedMap> finishedMapOf(std::string_view roomFile, const GameFileReader& read)
{
    const std::vector<std::string> packets = savePacketsOf(read, roomFile);

    if (packets.empty())
    {
        return std::nullopt;
    }

    const FitText room(packets.front());
    std::optional<FinishedMap> finished =
        finishedMission(room.find(MULTIPLAYER_BLOCK, MCMissionNameKey).value_or(std::string()), read);

    if (finished.has_value())
    {
        finished->RoomFile = roomFile;
        finished->Title = room.find(MULTIPLAYER_BLOCK, "LongMissionName").value_or(std::string());
    }

    return finished;
}

std::optional<FinishedMap> finishedSoloOf(const std::string& mission, std::string_view saveFile,
                                          const GameFileReader& read)
{
    std::optional<FinishedMap> finished = finishedMission(mission, read);

    if (finished.has_value())
    {
        finished->RoomFile = saveFile;
        finished->IsMatch = false;
    }

    return finished;
}

std::optional<MissionReadBack> readMissionBack(EditorMap& map, DaoDatabase& database, const FinishedMap& finished,
                                               const GameFileReader& read)
{
    const std::optional<std::string> fit = gameTextOf(read, MISSIONS_FOLDER, finished.Mission, FIT_EXTENSION);

    if (map.isMatchMap() != finished.IsMatch || !fit.has_value())
    {
        return std::nullopt;
    }

    return finished.IsMatch ? MatchReader(static_cast<MultiMap&>(map), database, finished, read, *fit).run()
                            : readSoloMission(static_cast<SingleMap&>(map), database, finished, read, *fit);
}
