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
        constexpr size_t MostPackets = 16;
        constexpr uint32_t KindShift = 29;
        constexpr uint32_t PlaceMask = (1u << KindShift) - 1;
        constexpr uint32_t Raw = 0;
        constexpr uint32_t Packed = 2;
        // LZDecomp's limits: a code has nine bits or more, and gives a string of its 4096 at most, and one letter.
        constexpr size_t MostPacked = 16 * 1024;
        constexpr size_t MostOfACode = (1u << 12) + 1;
        std::vector<std::string> packets;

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
            else if (place >> KindShift == Packed && end - start > NumberSize && end - start <= MostPacked)
            {
                // Its size unpacked, then its data.
                const size_t size = end - start - NumberSize;
                std::vector<uint8_t> unpacked(size * MostOfACode);
                const int32_t length = LZDecomp(unpacked, std::span(bytes).subspan(start + NumberSize, size));
                packet.assign(unpacked.begin(), unpacked.begin() + length);
            }
        }

        return packets;
    }

    std::vector<std::string> roomPacketsOf(const GameFileReader& read, std::string_view roomFile)
    {
        const std::optional<std::vector<uint8_t>> bytes = roomFile.empty() ? std::nullopt : read(roomFile);
        return bytes.has_value() ? packetsOf(*bytes) : std::vector<std::string>();
    }

    /// <summary>A text in memory as the file MissionText::read takes.</summary>
    class TextInMemory : public CStdioFile
    {
    public:
        explicit TextInMemory(std::string_view text) : _text(text) {}

        LPTSTR ReadString(LPTSTR line, UINT size) override
        {
            UINT length = 0;

            while (length + 1 < size && _at < _text.size())
            {
                line[length++] = _text[_at];

                if (_text[_at++] == '\n')
                {
                    break;
                }
            }

            line[length] = '\0';
            return length > 0 ? line : nullptr;
        }

        ULONGLONG GetPosition() const override { return _at; }
        ULONGLONG GetLength() const override { return _text.size(); }

    private:
        std::string_view _text;
        size_t _at = 0;
    };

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
            const std::vector<std::string> packets = roomPacketsOf(_read, _finished.RoomFile);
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

            // The areas' flags too: with its area read, a flag isn't a marker of the mission's own (missionOf).
            for (const EditorObject* object : _map.objects)
            {
                if (isAreaFlag(object->id))
                {
                    mission.Markers.push_back({.Col = object->cellCol, .Row = object->cellRow});
                }
            }

            readDropZones(mission);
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

        /// <summary>The first half of the drop zones are team 1's, the rest team 2's: three each.</summary>
        void readDropZones(MCMissionSource& mission)
        {
            constexpr int32_t MostZones = static_cast<int32_t>(TEAMS * MCMissionLimit::DropZones);
            const int32_t count = _fit.whole(CAMPAIGN_BLOCK, "NumDropZones");
            bool hasPlaces = true;
            bool hasDirections = true;

            for (int32_t zone = 0; zone < limited(count, 0, MostZones, "The number of drop zones"); zone++)
            {
                const std::string block = std::format("DropZone{}", zone);
                const std::optional<MCMapCell> cell = placeIn(block);

                if (!cell.has_value())
                {
                    note("Drop zone {} is not on the map.", zone + 1);
                    continue;
                }

                const MCDropZoneFormation formation{.Facing = facingIn(block, hasDirections),
                                                    .Square = squareIn(block, hasPlaces)};
                mission.DropZones[static_cast<size_t>(zone) / MCMissionLimit::DropZones].push_back(
                    {.At = *cell, .Formation = formation});
            }

            if (!hasPlaces)
            {
                note(
                    "The 'Mechs in the drop zones have special positions. Your copy has squares of the standard size.");
            }

            if (!hasDirections)
            {
                note("The 'Mechs in the drop zones have special directions. Your copy has the nearest standard ones.");
            }

            if (const int32_t tune = _fit.whole(MUSIC_BLOCK, "scenarioTuneNum"); tune != 0)
            {
                note("The mission plays music track {}. Your copy plays track 0.", tune);
            }
        }

        /// <summary>The briefings, straight onto the map.</summary>
        void readTexts()
        {
            readBriefing(_match.missionText, TEAM_WORDS[0]);
            readBriefing(_match.clanText, TEAM_WORDS[1]);
        }

        void readBriefing(MissionText& text, const TeamWords& words)
        {
            const std::string name = _fit.find(CAMPAIGN_BLOCK, words.briefingKey).value_or(std::string());
            const std::optional<std::string> file = gameTextOf(_read, MISSIONS_FOLDER, name, {});
            text = MissionText();

            if (!file.has_value())
            {
                note("{}'s briefing file {} is missing.", sideName(words.side), inQuotes(name));
                return;
            }

            if (isEditorsBriefing(*file))
            {
                TextInMemory lines(*file);
                text.read(lines);
            }
            else
            {
                note("{}'s briefing {} has a different layout. The editor put all the text after the title in the "
                     "dispatch.",
                     sideName(words.side), inQuotes(name));
                readPlainBriefing(text, plainText(*file));
            }

            const std::string whose = std::format("{}'s briefing", sideName(words.side));
            cut(text.title, MCMissionLimit::Title, whose + "'s title");
            cut(text.dispatch, MCMissionLimit::Briefing, whose);
            cut(text.fireSupport, MCMissionLimit::Briefing, whose + "'s fire support");
            cut(text.tacticalNotice, MCMissionLimit::Briefing, whose + "'s tactical warning");
            cut(text.closing, MCMissionLimit::Briefing, whose + "'s tactical notice");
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

            const std::map<std::string, long> directions = escortDirections();
            putMission(_map, reading.Mission);
            keepDirections(directions);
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
        /// The directions of the units that escort another, by the units' names. The 1998 editor's are its list's places, 0 to
        /// 7, where the game takes degrees: a mission's text says all of those "ahead", and the map keeps the number.
        /// </summary>
        std::map<std::string, long> escortDirections() const
        {
            std::map<std::string, long> directions;

            for (const EditorObject* const unit : _map.movers)
            {
                if (const auto* const escort = escortOf(*unit); escort != nullptr)
                {
                    directions[unit->name] = escort->direction.value;
                }
            }

            return directions;
        }

        void keepDirections(const std::map<std::string, long>& directions)
        {
            for (const EditorObject* const unit : _map.movers)
            {
                const auto kept = directions.find(unit->name);
                EscortBrain* const escort = kept != directions.end() ? escortOf(*unit) : nullptr;

                if (escort != nullptr && MCEscortDirection::Of(static_cast<int32_t>(kept->second)) ==
                                             MCEscortDirection::Of(static_cast<int32_t>(escort->direction.value)))
                {
                    escort->direction.value = kept->second;
                }
            }
        }

        static EscortBrain* escortOf(const EditorObject& unit)
        {
            UnitBrain* const brain = static_cast<const MoverObject&>(unit).brain;
            return brain != nullptr && brain->type == BRAIN_ESCORT ? static_cast<EscortBrain*>(brain) : nullptr;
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

        /// <summary>What a line does in a map maker's words, ", which fails team 1's objective 2"; empty for one that says it.</summary>
        static std::string explained(const std::string& deed)
        {
            struct Meaning
            {
                std::string_view form;
                std::string_view says;
            };

            static constexpr auto Meanings =
                std::to_array<Meaning>({{"setobjectivestatus(?,success)", ", which meets team {}'s objective {}"},
                                        {"setobjectivestatus(?,failed)", ", which fails team {}'s objective {}"},
                                        {"objectcreate(?)", ", which brings a unit in"}});

            for (const auto& [form, says] : Meanings)
            {
                if (const auto parts = partsOf(deed, form); parts.has_value())
                {
                    const std::string& number = parts->front();
                    const size_t point = number.find('.');
                    const std::string team = number.substr(0, point);
                    const std::string place = point != std::string::npos ? number.substr(point + 1) : std::string();
                    return std::vformat(says, std::make_format_args(team, place));
                }
            }

            return {};
        }

        /// <summary>The check a line is in, ", under "if (isdead(x)) then""; empty for one in none.</summary>
        static std::string whereOf(const ScriptDifference& difference, const MissionScript& script)
        {
            return difference.in != nullptr && difference.in->text.starts_with("if ") &&
                           difference.in->text != "if isserver"
                       ? std::format(", under {}", inQuotes(script.lines[difference.in->line].said))
                       : std::string();
        }

        /// <summary>Adds the lines of <paramref name="deed"/> and what is in it, each once.</summary>
        static void addLines(const ScriptDeed& deed, const ScriptDifference& difference,
                             std::map<size_t, std::pair<const ScriptDeed*, const ScriptDifference*>>& lines)
        {
            lines.try_emplace(deed.line, &deed, &difference);

            for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
            {
                for (const ScriptDeed& one : *inside)
                {
                    addLines(one, difference, lines);
                }
            }
        }

        /// <summary>Says which of the script's lines the map maker wrote: what they do isn't in the mission.</summary>
        void noteOwnLines(const std::vector<ScriptDifference>& differences)
        {
            std::map<size_t, std::pair<const ScriptDeed*, const ScriptDifference*>> own;

            for (const ScriptDifference& difference : differences)
            {
                addLines(*difference.deed, difference, own);
            }

            std::erase_if(own,
                          [this](const auto& line)
                          {
                              const auto& [deed, difference] = line.second;
                              return isOfGone(deed->text) || (deed == difference->deed && isNoted(*difference));
                          });
            _result.IsScriptLost = _result.IsScriptLost || !own.empty();

            if (own.size() > LINES_QUOTED)
            {
                const ScriptLine& first = _script.lines[own.begin()->first];
                note("The editor cannot read {} of the {} lines in the script. Your copy will not have them. The first "
                     "is {}: {}.",
                     own.size(), _script.lines.size(), _script.placeOf(first), inQuotes(first.said));
                return;
            }

            for (const auto& [index, found] : own)
            {
                const auto& [deed, difference] = found;
                const ScriptLine& line = _script.lines[index];
                note("The editor cannot read {}: {}{}{}. Your copy will not have it.", _script.placeOf(line),
                     inQuotes(line.said), explained(deed->text),
                     deed == difference->deed ? whereOf(*difference, _script) : std::string());
            }
        }

        /// <summary>Whether a line is about a building that isn't there.</summary>
        bool isOfGone(const std::string& deed) const
        {
            return !_gone.empty() && std::ranges::any_of(scriptWords(deed), [this](const std::string& word)
                                                         { return _gone.contains(word); });
        }

        /// <summary>Says which checks ask for something else in <paramref name="written"/>, a save's script.</summary>
        void noteChanged(const std::vector<ScriptChange>& changed, const MissionScript& written)
        {
            const size_t shown = changed.size() <= LINES_QUOTED ? changed.size() : 1;
            _result.IsScriptLost = _result.IsScriptLost || !changed.empty();

            for (const ScriptChange& change : std::span(changed).first(shown))
            {
                const ScriptLine& line = _script.lines[change.first->line];
                const std::string own = inQuotes(line.said);
                const std::string saved = inQuotes(written.lines[change.second->line].said);
                note("At {}, the script says {}. Your copy says {}.", _script.placeOf(line), own,
                     own != saved ? saved : "the same about another place or number");
            }

            if (shown < changed.size())
            {
                note("{} more checks in the script are different in your copy.", changed.size() - shown);
            }
        }

        /// <summary>Says which lines a save writes in another order.</summary>
        void noteMoved(const std::vector<ScriptDifference>& moved)
        {
            const size_t shown = moved.size() <= LINES_QUOTED ? moved.size() : 1;
            _result.IsScriptLost = _result.IsScriptLost || !moved.empty();

            for (const ScriptDifference& difference : std::span(moved).first(shown))
            {
                const ScriptLine& line = _script.lines[difference.deed->line];
                const ScriptLine& before = _script.lines[difference.in->line];
                note("At {}, {} comes after {}, {}. Your copy has them in the opposite order.", _script.placeOf(line),
                     inQuotes(line.said), _script.placeOf(before), inQuotes(before.said));
            }

            if (shown < moved.size())
            {
                note("{} more lines of the script are in a different order in your copy.", moved.size() - shown);
            }
        }

        /// <summary>Whether <paramref name="difference"/> is in a note of its own (<see cref="_noted"/>).</summary>
        bool isNoted(const ScriptDifference& difference) const
        {
            const std::string& deed = difference.deed->text;
            const std::string in = difference.in != nullptr ? difference.in->text : std::string();
            return _noted.contains({in, deed}) || _noted.contains({in, deed.substr(0, deed.find('='))});
        }

        /// <summary>
        /// Adds what is in <paramref name="deed"/> to <paramref name="deciding"/> where it meets or fails an objective or
        /// brings a unit in, and counts the rest in <paramref name="plain"/>.
        /// </summary>
        static void addInside(const ScriptDeed& deed, std::vector<ScriptDifference>& deciding, size_t& plain)
        {
            for (const std::vector<ScriptDeed>* const inside : {&deed.then, &deed.otherwise})
            {
                for (const ScriptDeed& one : *inside)
                {
                    if (explained(one.text).empty())
                    {
                        plain++;
                    }
                    else
                    {
                        deciding.push_back({.deed = &one, .in = &deed});
                    }

                    addInside(one, deciding, plain);
                }
            }
        }

        /// <summary>Says what <paramref name="written"/>, a save's script, does that the map's doesn't.</summary>
        void noteAdded(std::vector<ScriptDifference> differences, const MissionScript& written)
        {
            // A partial one goes with the objective a team has only while it is written.
            std::erase_if(differences,
                          [this](const ScriptDifference& difference)
                          {
                              const ScriptDeed& deed = *difference.deed;
                              return deed.isPartial || isNoted(difference) || isOfUnnamed(deed);
                          });
            // A check only the save's has is one difference, whatever is in it.
            const bool isQuotedWhole = differences.size() <= LINES_QUOTED;
            std::vector<ScriptDifference> deciding;
            size_t plainInside = 0;

            for (const ScriptDifference& difference : differences)
            {
                addInside(*difference.deed, deciding, plainInside);
            }

            differences.insert(differences.end(), deciding.begin(), deciding.end());
            _result.IsScriptLost =
                _result.IsScriptLost || std::ranges::any_of(differences, [](const ScriptDifference& difference)
                                                            { return !explained(difference.deed->text).empty(); });
            // The same line for several buildings is said for the first.
            struct Added
            {
                const ScriptDifference* first = nullptr;
                size_t count = 0;
            };

            std::vector<Added> added;
            std::map<std::string, size_t> places;

            for (const ScriptDifference& difference : differences)
            {
                const std::string alike = withoutBuildings(difference.deed->text) + '\n' +
                                          (difference.in != nullptr ? withoutBuildings(difference.in->text) : "");
                const auto [place, isNew] = places.try_emplace(alike, added.size());

                if (isNew)
                {
                    added.push_back({.first = &difference, .count = 0});
                }

                added[place->second].count++;
            }

            const auto quoted = [&written](const ScriptDifference& difference)
            {
                return std::format("{}{}{}", inQuotes(written.lines[difference.deed->line].said),
                                   explained(difference.deed->text), whereOf(difference, written));
            };

            // Of many, those that meet or fail an objective or bring a unit in are each said, and the rest together.
            if (!isQuotedWhole)
            {
                const auto isPlain = [](const Added& one) { return explained(one.first->deed->text).empty(); };
                const auto plain = std::ranges::stable_partition(added, std::not_fn(isPlain));

                if (plain.size() > 1)
                {
                    const size_t lines = std::transform_reduce(plain.begin(), plain.end(), plainInside, std::plus{},
                                                               [](const Added& one) { return one.count; });
                    note("Your copy adds {} lines to the script. The first is {}.", lines,
                         quoted(*plain.front().first));
                    added.erase(plain.begin(), plain.end());
                }
            }

            for (const auto& [first, count] : added)
            {
                note("Your copy adds {} to the script{}.", quoted(*first),
                     count > 1 ? std::format(", and {} like it for other buildings", count - 1) : std::string());
            }
        }

        /// <summary><paramref name="deed"/> with "#" for each building.</summary>
        static std::string withoutBuildings(const std::string& deed)
        {
            constexpr std::string_view Digits = "0123456789";
            std::string text;

            for (size_t at = 0; at < deed.size();)
            {
                text += deed[at];
                at = deed[at] == '#' ? (std::min)(deed.find_first_not_of(Digits, at + 1), deed.size()) : at + 1;
            }

            return text;
        }

        /// <summary>Whether a line is about one of the ground's buildings the script says nothing of, which have a note.</summary>
        bool isOfUnnamed(const ScriptDeed& deed) const
        {
            const std::vector<std::string> words = scriptWords(deed.text);

            for (size_t word = 1; word < words.size(); word++)
            {
                if (words[word - 1] == "#" && _unnamed.contains(wholeNumberOf(words[word]).value_or(0)))
                {
                    return true;
                }
            }

            const auto isIt = [this](const ScriptDeed& one) { return isOfUnnamed(one); };
            return std::ranges::any_of(deed.then, isIt) || std::ranges::any_of(deed.otherwise, isIt);
        }

        /// <summary>The room file's packet with the map's description.</summary>
        static constexpr size_t DESCRIPTION_PACKET = 1;

        MultiMap& _match;
    };
}

std::optional<FinishedMap> finishedMapOf(std::string_view roomFile, const GameFileReader& read)
{
    const std::vector<std::string> packets = roomPacketsOf(read, roomFile);

    if (packets.empty())
    {
        return std::nullopt;
    }

    FinishedMap finished{.RoomFile = std::string(roomFile), .Mission = {}, .Terrain = {}, .Title = {}, .Script = {}};
    const FitText room(packets.front());
    finished.Mission = room.find(MULTIPLAYER_BLOCK, MCMissionNameKey).value_or(std::string());
    finished.Title = room.find(MULTIPLAYER_BLOCK, "LongMissionName").value_or(std::string());
    const std::optional<std::string> fit = gameTextOf(read, MISSIONS_FOLDER, finished.Mission, FIT_EXTENSION);

    if (!fit.has_value())
    {
        return std::nullopt;
    }

    const FitText settings(*fit);
    finished.Terrain = settings.find("TerrainSystem", "TerrainFileName").value_or(finished.Mission);
    finished.Script = scriptOf(settings, finished.Mission);

    // The mission is read without a script that has no file's name, which is said then.
    if (!isFileName(finished.Script))
    {
        finished.Script = finished.Mission;
    }

    return isFileName(finished.Terrain) ? std::optional(std::move(finished)) : std::nullopt;
}

std::optional<MissionReadBack> readMissionBack(EditorMap& map, DaoDatabase& database, const FinishedMap& finished,
                                               const GameFileReader& read)
{
    const std::optional<std::string> fit = gameTextOf(read, MISSIONS_FOLDER, finished.Mission, FIT_EXTENSION);

    if (!map.isMatchMap() || !fit.has_value())
    {
        return std::nullopt;
    }

    return MatchReader(static_cast<MultiMap&>(map), database, finished, read, *fit).run();
}
