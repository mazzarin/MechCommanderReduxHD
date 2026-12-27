#include "stdafx.h"
#include "MissionReadBack.h"

#include <charconv>
#include <expected>
#include <format>
#include <functional>
#include <numeric>
#include <set>
#include <span>
#include <sstream>
#include <tuple>
#include <utility>

#include "BuildingLooks.h"
#include "ControlLink.h"
#include "DaoDatabase.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "MissionForce.h"
#include "MissionScriptMeaning.h"
#include "MissionScriptText.h"
#include "MissionStock.h"
#include "MissionWriteBack.h"
#include "MoverObject.h"
#include "MultiMap.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "PilotRecord.h"
#include "StaticObject.h"
#include "UnitBrain.h"
#include "lib/MCLz.h"
#include "mission/MCOrdersScript.h"
#include "platform/MCWindows1252.h"

namespace
{
    /// <summary>The lines of a script that a note each quotes; of more, one note says how many there are.</summary>
    constexpr size_t LINES_QUOTED = 20;
    /// <summary>The units or buildings that a note each names; of more, one note names the first.</summary>
    constexpr size_t PIECES_NAMED = 3;
    /// <summary>The longest line a note quotes.</summary>
    constexpr size_t MOST_QUOTED = 120;
    /// <summary>The most notes a map gets; of more, one says how many there are.</summary>
    constexpr size_t MOST_NOTES = 200;
    constexpr size_t TEAMS = 2;
    /// <summary>The most units a mission has that are read: far past a map's.</summary>
    constexpr int32_t MOST_UNITS = 1000;
    /// <summary>The most objectives a mission has that are read.</summary>
    constexpr int32_t MOST_OBJECTIVES = 32;
    constexpr int32_t SECONDS_A_MINUTE = 60;

    /// <summary>Where the units' orders are.</summary>
    constexpr std::string_view WARRIORS_FOLDER = "data\\missions\\warriors\\";
    /// <summary>Where the units' files are, those of a mission's own among them.</summary>
    constexpr std::string_view PROFILES_FOLDER = "data\\missions\\profiles\\";
    constexpr std::string_view FIT_EXTENSION = ".fit";
    constexpr std::string_view SCRIPT_EXTENSION = ".abl";
    constexpr std::string_view OBJECTIVES_BLOCK = "Objectives";
    constexpr std::string_view CAMPAIGN_BLOCK = "Campaign";
    constexpr std::string_view TEAMS_BLOCK = "Teams";
    constexpr std::string_view WARRIORS_BLOCK = "Warriors";
    constexpr std::string_view PARTS_BLOCK = "Parts";
    constexpr std::string_view ENVIRONMENT_BLOCK = "Environment";
    constexpr std::string_view MULTIPLAYER_BLOCK = "Multiplayer";
    constexpr std::string_view POINTS_BLOCK = "ResourcePoints";
    constexpr std::string_view MUSIC_BLOCK = "Music";

    /// <summary>What a team is called in a script (FitAblObjectives.cpp).</summary>
    struct TeamWords
    {
        int32_t side;
        std::string_view force;
        std::string_view enemyForce;
        /// <summary>The flag that all its enemy's units are dead.</summary>
        std::string_view enemyDead;
        std::string_view sideWord;
        /// <summary>Its .fit blocks and keys.</summary>
        std::string_view artilleryBlock;
        std::string_view briefingKey;
    };

    constexpr std::array<TeamWords, TEAMS> TEAM_WORDS = {{
        {.side = MCMapSide::Team1,
         .force = "player_force",
         .enemyForce = "clan_force",
         .enemyDead = "clanforcedead",
         .sideWord = "inner_sphere",
         .artilleryBlock = "ISArtillery",
         .briefingKey = "ISBriefingFile"},
        {.side = MCMapSide::Team2,
         .force = "clan_force",
         .enemyForce = "player_force",
         .enemyDead = "playerforcedead",
         .sideWord = "clan",
         .artilleryBlock = "ClanArtillery",
         .briefingKey = "ClanBriefingFile"},
    }};

    /// <summary>A side as a script says it: its name in the game's includes, or its number.</summary>
    struct SideWord
    {
        std::string_view word;
        int32_t side;
    };

    constexpr std::array<SideWord, 5> SIDE_WORDS = {{{"neutral", MCMapSide::Neutral},
                                                     {"clan", MCMapSide::Team2},
                                                     {"inner_sphere", MCMapSide::Team1},
                                                     {"renegades", MCMapSide::Third},
                                                     {"3", MCMapSide::Third}}};

    std::optional<int32_t> sideOf(std::string_view word)
    {
        const auto found = std::ranges::find(SIDE_WORDS, word, &SideWord::word);
        return found != SIDE_WORDS.end() ? std::optional(found->side) : std::nullopt;
    }

    /// <summary>The words of a mission's text for <paramref name="side"/>: "team 1".</summary>
    std::string_view sideName(int32_t side)
    {
        return MCMissionWords::MatchSides[static_cast<size_t>(side)];
    }

    /// <summary>The same in a sentence: "the third side".</summary>
    std::string sideInSentence(int32_t side)
    {
        return std::format("{}{}", side == MCMapSide::Third ? "the " : "", sideName(side));
    }

    /// <summary>A file's text (Windows-1252, one letter a byte) in a note, cut where it is too long.</summary>
    std::string inQuotes(std::string_view text)
    {
        const std::string shown = MCWindows1252::Utf8Of(std::string(text.substr(0, MOST_QUOTED)));
        return std::format("\"{}{}\"", shown, text.size() > MOST_QUOTED ? "..." : "");
    }

    std::string counted(size_t count, std::string_view one, std::string_view many)
    {
        return std::format("{} {}", count, count == 1 ? one : many);
    }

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

    /// <summary>A building the script names, or gives a side.</summary>
    struct FoundBuilding
    {
        /// <summary>What the script calls it, as written; empty for one it only has the number of.</summary>
        std::string name;
        EditorObject* object = nullptr;
        /// <summary>The side the script puts it on, and the one it says that is ("...Alignment = CLAN;").</summary>
        std::optional<int32_t> side;
        std::optional<int32_t> alignment;
        /// <summary>What it controls, in the script's order.</summary>
        std::vector<EditorObject*> controlled;
        /// <summary>Its name for a player and its animation (EditorObject::label, animation).</summary>
        std::string label;
        int32_t animation = 0;
    };

    /// <summary>What a check of an objective asks.</summary>
    struct FoundAction
    {
        MCObjectiveKind kind = MCObjectiveKind::DestroyAll;
        EditorObject* target = nullptr;
        /// <summary>An area's centre and radius.</summary>
        int32_t x = 0;
        int32_t y = 0;
        int32_t radius = 0;
        /// <summary>Whether all units must be there, and no enemy near.</summary>
        bool allUnits = false;
        bool clearOfEnemies = false;
        /// <summary>How many enemies, 0 for all of them, and whether those that withdrew count.</summary>
        int32_t number = 0;
        bool withdrawnCount = false;
        bool afterPrevious = false;
        /// <summary>Its own time limit in seconds, 0 for none.</summary>
        int32_t timeLimit = 0;
    };

    /// <summary>The values a script has set by one of its lines: "x = 44680;", "aPoint[0] = 128;".</summary>
    struct ScriptValues
    {
        std::optional<int32_t> x;
        std::array<std::optional<int32_t>, 3> point;
    };

    /// <summary>The name of the script the settings <paramref name="fit"/> of the mission <paramref name="mission"/> give.</summary>
    std::string scriptOf(const FitText& fit, const std::string& mission)
    {
        return fit.find("Script", "ScenarioScript").value_or(mission);
    }

    /// <summary>Reads a finished map's mission onto its ground: <see cref="readMissionBack"/>.</summary>
    class MissionReader
    {
    public:
        MissionReader(MultiMap& map, DaoDatabase& database, const FinishedMap& finished, const GameFileReader& read,
                      std::string_view fit)
            : _map(map)
            , _database(database)
            , _finished(finished)
            , _read(read)
            , _fitText(fit)
            , _fit(fit)
            , _script(read, scriptOf(_fit, finished.Mission))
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
        template <typename... Values> void note(std::format_string<Values...> text, Values&&... values)
        {
            std::string said = std::format(text, std::forward<Values>(values)...);

            // A team's name, "team 1", may come first.
            if (!said.empty() && said.front() >= 'a' && said.front() <= 'z')
            {
                said.front() = static_cast<char>(said.front() - 'a' + 'A');
            }

            if (std::ranges::contains(_result.Notes, said))
            {
                return;
            }

            if (_result.Notes.size() >= MOST_NOTES)
            {
                _notesLeftOut++;
                return;
            }

            _result.Notes.push_back(std::move(said));
        }

        /// <summary>
        /// <paramref name="text"/>, in Windows-1252, up to the <paramref name="most"/> letters a mission's text takes; a note
        /// where there are more.
        /// </summary>
        std::string cut(std::string text, size_t most, std::string_view what)
        {
            if (text.size() > most)
            {
                note("{} has {} letters. Your copy keeps the first {}.", what, text.size(), most);
                text.resize(most);
            }

            return text;
        }

        void cut(CString& text, size_t most, std::string_view what)
        {
            text = cut(std::string(text.GetString()), most, what).c_str();
        }

        void noteUnreadFiles()
        {
            for (const std::string& file : _script.missing)
            {
                note("The script file {} is missing. The editor cannot read what it does.", inQuotes(file));
            }

            if (_script.hasMoreFiles)
            {
                note("The script has too many files. The editor read {} of them.", _script.files.size());
            }

            if (_script.hasMoreLines)
            {
                note("The script has too many lines. The editor read the first {}.", _script.lines.size());
            }
        }

        /// <summary>
        /// The .fit's <paramref name="key"/>, from <paramref name="least"/> to <paramref name="most"/>; a note where it isn't.
        /// </summary>
        int32_t limited(int32_t value, int32_t least, int32_t most, std::string_view what)
        {
            const int32_t kept = (std::clamp)(value, least, most);

            if (kept != value)
            {
                note("{} is {}. The editor allows {} to {}, so your copy has {}.", what, value, least, most, kept);
            }

            return kept;
        }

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

        /// <summary>
        /// A time limit of <paramref name="seconds"/> as a mission's text takes it, from <paramref name="leastMinutes"/>
        /// on: to the second up to 99:59, and past that in whole minutes. A note where it isn't one.
        /// </summary>
        int32_t timeKept(int32_t seconds, int32_t leastMinutes, std::string_view what)
        {
            const int32_t kept =
                limited(seconds, leastMinutes * SECONDS_A_MINUTE, MCMissionLimit::TimeLimitMinutes * SECONDS_A_MINUTE,
                        std::format("{}, in seconds,", what));
            const int32_t over = kept > MCUnitEntry::Latest ? kept % SECONDS_A_MINUTE : 0;

            if (over > 0)
            {
                note("{} is {} seconds. After {}, the editor uses whole minutes, so your copy has {} minutes.", what,
                     kept, MCUnitEntryTimeText(MCUnitEntry::Latest), kept / SECONDS_A_MINUTE);
            }

            return kept - over;
        }

        void readEnvironment(MCMissionSource& mission)
        {
            const std::string time = lowerOf(_fit.find(ENVIRONMENT_BLOCK, "TimeOfDay").value_or(std::string()));
            const auto word = std::ranges::find(MCMissionWords::TimesOfDay, std::string_view(time));

            if (word != MCMissionWords::TimesOfDay.end())
            {
                mission.TimeOfDay = static_cast<int32_t>(word - MCMissionWords::TimesOfDay.begin());
            }

            const std::string sky = lowerOf(_fit.find(ENVIRONMENT_BLOCK, "Weather").value_or(std::string()));
            const auto weather = std::ranges::find_if(MISSION_WEATHERS, [&sky](const MissionWeather& one)
                                                      { return lowerOf(one.name) == sky; });

            if (weather != MISSION_WEATHERS.end())
            {
                mission.Weather = static_cast<int32_t>(weather->value);
            }
        }

        MCMapCell cellAt(int32_t x, int32_t y) const
        {
            MCMapCell cell;
            _map.worldToCell(x, y, &cell.Col, &cell.Row);
            return cell;
        }

        /// <summary>The cell of a place in map units; none off the ground.</summary>
        std::optional<MCMapCell> groundAt(double x, double y) const
        {
            // Past any ground's: a map unit isn't more than a cell.
            constexpr double Furthest = 1'000'000.0;

            if (!(std::abs(x) <= Furthest) || !(std::abs(y) <= Furthest))
            {
                return std::nullopt;
            }

            const MCMapCell cell = cellAt(static_cast<int32_t>(x), static_cast<int32_t>(y));
            return _map.isCellInGrid(cell.Col, cell.Row) ? std::optional(cell) : std::nullopt;
        }

        /// <summary>A place of <paramref name="block"/>; none off the ground.</summary>
        std::optional<MCMapCell> placeIn(const std::string& block) const
        {
            const std::optional<double> x = _fit.number(block, "PositionX");
            const std::optional<double> y = _fit.number(block, "PositionY");
            return x.has_value() && y.has_value() ? groundAt(*x, *y) : std::nullopt;
        }

        /// <summary>A number of <paramref name="block"/>, <paramref name="start"/> for one it hasn't.</summary>
        double numberIn(const std::string& block, std::string_view key, size_t unit, double start)
        {
            return _fit.number(block, std::format("{}{}", key, unit)).value_or(start);
        }

        /// <summary>
        /// How many times the size of the editor's the square of <paramref name="block"/>'s units is, if it goes
        /// <paramref name="way"/>.
        /// </summary>
        std::optional<double> spacingOf(const std::string& block, size_t way)
        {
            // A place is in whole units of the world.
            constexpr double Near = 1.0;
            const MCDropZone::Square& square = MCDropZone::Squares[way];
            std::array<std::pair<double, double>, MCDropZone::Others> places;

            for (size_t i = 0; i < places.size(); i++)
            {
                places[i] = {numberIn(block, "OffsetX", i + 1, square[i].X),
                             numberIn(block, "OffsetY", i + 1, square[i].Y)};
            }

            const double spacing = std::hypot(places[0].first, places[0].second) / std::hypot(square[0].X, square[0].Y);
            const bool isSquare = std::ranges::equal(places, square,
                                                     [spacing](const auto& place, const MCDropZone::Offset& offset)
                                                     {
                                                         return std::abs(place.first - spacing * offset.X) <= Near &&
                                                                std::abs(place.second - spacing * offset.Y) <= Near;
                                                     });
            return isSquare && spacing > 0.0 ? std::optional(spacing) : std::nullopt;
        }

        /// <summary>
        /// The way the square of <paramref name="block"/>'s units goes; notes in <paramref name="isExact"/> one the editor
        /// hasn't.
        /// </summary>
        int32_t squareIn(const std::string& block, bool& isExact)
        {
            constexpr int32_t Units = static_cast<int32_t>(MCDropZone::Others) + 1;
            const bool isWhole = _fit.whole(block, "NumSlots", Units) == Units &&
                                 numberIn(block, "OffsetX", 0, 0.0) == 0.0 && numberIn(block, "OffsetY", 0, 0.0) == 0.0;

            for (size_t way = 0; way < MCDropZone::Squares.size(); way++)
            {
                if (const std::optional<double> spacing = spacingOf(block, way); spacing.has_value())
                {
                    isExact = isExact && isWhole && *spacing == 1.0;
                    return static_cast<int32_t>(way);
                }
            }

            isExact = false;
            return 0;
        }

        /// <summary>
        /// The way <paramref name="block"/>'s units face, the first's; notes in <paramref name="isExact"/> units that face
        /// another, or between two.
        /// </summary>
        int32_t facingIn(const std::string& block, bool& isExact)
        {
            const double first = numberIn(block, "Rotation", 0, 0.0);
            const auto ways = static_cast<int32_t>(MCMissionWords::Ways.size());
            const auto nearest = static_cast<int32_t>(
                std::lround(std::remainder(first, MCDropZone::WholeTurn) / MCDropZone::DegreesAWay));
            const int32_t facing = (nearest + ways) % ways;

            for (size_t unit = 0; unit <= MCDropZone::Others; unit++)
            {
                const double apart = numberIn(block, "Rotation", unit, first) - MCDropZone::DegreesOf(facing);
                isExact = isExact && std::remainder(apart, MCDropZone::WholeTurn) == 0.0;
            }

            return facing;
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
            readBriefing(_map.missionText, TEAM_WORDS[0]);
            readBriefing(_map.clanText, TEAM_WORDS[1]);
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

        /// <summary>
        /// Whether a briefing is laid out as the map editor lays one out (MissionText::write), line by line: MissionText::read
        /// takes the lines between its texts and each text's codes for granted, whatever they say.
        /// </summary>
        static bool isEditorsBriefing(const std::string& text)
        {
            constexpr std::string_view Rule = "%fc5%c----------%n";
            // What each part's lines start with, from the one its text starts with, and the lines that end it.
            constexpr std::array<std::string_view, 5> SupportLines = {
                "%fc6FIRE SUPPORT:%n", "%fc2%t12ARTILLERY:", "%t12SENSOR PROBE:", "%t12CAMERA DRONE:", Rule};
            constexpr std::array<std::string_view, 2> WarningLines = {Rule, "%fc1%fm%c**TACTICAL WARNING**%n"};
            constexpr std::array<std::string_view, 1> NoticeLines = {"%fm%fc6%c**TACTICAL NOTICE**%n"};
            constexpr std::array<std::string_view, 1> EndLines = {"%fc6<<<<END DISPATCH"};
            constexpr std::string_view TextEnd = "%n%n";
            constexpr std::string_view TitleStart = "%fc6%c***";
            constexpr std::string_view TitleEnd = "***%n";
            constexpr size_t HeadLines = 3;
            std::vector<std::string_view> lines;

            for (size_t at = 0; at < text.size();)
            {
                const size_t end = (std::min)(text.find('\n', at), text.size());
                lines.push_back(std::string_view(text).substr(at, end - at));
                at = end + 1;
            }

            if (lines.size() < HeadLines || lines[0] != "%fm%fc1%c****CLASSIFIED****%n" ||
                lines[1] != "%fs" + std::string(Rule) || !lines[2].starts_with(TitleStart) ||
                !lines[2].ends_with(TitleEnd))
            {
                return false;
            }

            size_t at = HeadLines;
            const auto isPart = [&](std::string_view start, std::span<const std::string_view> after)
            {
                if (at >= lines.size() || !lines[at].starts_with(start))
                {
                    return false;
                }

                // A text ends at the first line that is the next part's.
                const size_t next =
                    std::ranges::find_if(lines.begin() + static_cast<ptrdiff_t>(at), lines.end(),
                                         [&](std::string_view line) { return line.contains(after[0]); }) -
                    lines.begin();

                if (next == at || next + after.size() > lines.size() || !lines[next - 1].ends_with(TextEnd))
                {
                    return false;
                }

                at = next + after.size();
                return std::ranges::equal(after, std::span(lines).subspan(next, after.size()),
                                          [](std::string_view fixed, std::string_view line)
                                          { return line.starts_with(fixed); });
            };

            return isPart("%fc2", SupportLines) && isPart("%fc4", WarningLines) && isPart("%fc2%fs*", NoticeLines) &&
                   isPart("%fs%fc2*", EndLines) &&
                   std::ranges::all_of(lines.begin() + static_cast<ptrdiff_t>(at), lines.end(),
                                       [](std::string_view line) { return trimmed(line).empty(); });
        }

        /// <summary>
        /// A briefing the map maker laid out: its title, and all the rest for its dispatch, but for the lines a save writes
        /// around it (the CLASSIFIED head, the rules, END DISPATCH).
        /// </summary>
        static void readPlainBriefing(MissionText& text, const std::string& plain)
        {
            constexpr std::string_view Head = "****CLASSIFIED****";
            constexpr std::string_view End = "<<<<END DISPATCH";
            constexpr std::string_view Title = "***";
            constexpr std::string_view Break = "\r\n";
            std::string dispatch;
            std::istringstream lines(plain);

            for (std::string line; std::getline(lines, line);)
            {
                std::string_view said = trimmed(line);

                // It has no line break of its own: what the map maker wrote after it is on its line.
                if (said.starts_with(End))
                {
                    said = trimmed(said.substr(End.size()));
                }

                if (said == Head || (!said.empty() && said.find_first_not_of('-') == std::string::npos))
                {
                    continue;
                }

                if (text.title.IsEmpty() && said.size() > 2 * Title.size() && said.starts_with(Title) &&
                    said.ends_with(Title))
                {
                    text.title =
                        std::string(trimmed(said.substr(Title.size(), said.size() - 2 * Title.size()))).c_str();
                    continue;
                }

                dispatch.append(said).append(Break);
            }

            text.dispatch = std::string(trimmed(dispatch)).c_str();
        }

        /// <summary>
        /// A briefing's text without the codes of its look: "%n" is a line break, and "%c", "%fs", "%fc6" and "%t12" (as wide
        /// as they are) say how it is set.
        /// </summary>
        static std::string plainText(std::string_view text)
        {
            std::string plain;

            for (size_t at = 0; at < text.size(); at++)
            {
                if (text[at] != '%' || at + 1 >= text.size())
                {
                    plain += text[at] == '\n' ? "" : std::string(1, text[at]);
                    continue;
                }

                constexpr size_t TabCode = 3;
                constexpr size_t FontCode = 2;
                constexpr size_t ColorCode = 3;

                switch (text[++at])
                {
                    case 'n':
                        plain += "\r\n";
                        break;
                    case 't':
                        at += TabCode - 1;
                        break;
                    case 'f':
                        at += text.substr(at).starts_with("fc") ? ColorCode - 1 : FontCode - 1;
                        break;
                    default:
                        break;
                }
            }

            return plain;
        }

        /// <summary>
        /// The building the script means by number <paramref name="partId"/>: the one the game gives it, or the one the 1998
        /// editor did where the game has none of it, or another (findNumbersByCell).
        /// </summary>
        EditorObject* meantBy(int32_t partId) const
        {
            if (_isByCell)
            {
                return structureByCell(partId);
            }

            EditorObject* const object = _map.structureInFile(partId);
            return object != nullptr ? object : _map.structureOfOldNumber(partId);
        }

        /// <summary>The building the map editor numbers <paramref name="partId"/>: it counts a tile's buildings by their cells.</summary>
        EditorObject* structureByCell(int32_t partId) const
        {
            const int32_t index = partId - MCFirstStructurePartId;

            if (index < 0)
            {
                return nullptr;
            }

            const int32_t tile = index / MCStructurePartIdsPerTile;
            return _map.structureAt(tile / MCMapBlockTiles, tile % MCMapBlockTiles, index % MCStructurePartIdsPerTile);
        }

        /// <summary>
        /// Finds whether the script counts a tile's buildings by their cells, as the 1998 editor did, where the map's file has
        /// them in another order: the names it made up ("Perimeter_Alarm_016260003") are then those of other kinds of
        /// buildings than the game gives their numbers. The map maker meant the buildings of the names' kinds (BaseAssa's
        /// Perimeter Alarm, which the game takes for a tree).
        /// </summary>
        void findNumbersByCell()
        {
            for (const ScriptLine& line : linesOfInit())
            {
                const size_t equals = line.text.find('=');
                const std::string name = line.said.substr(0, line.said.find_first_of(" ="));

                if (equals == std::string::npos || !isMadeName(name))
                {
                    continue;
                }

                const int32_t number = partIdOf(std::string_view(line.text).substr(equals + 1)).value_or(0);
                const EditorObject* const inPlay = _map.structureInFile(number);
                const EditorObject* const byCell = structureByCell(number);

                if (inPlay == nullptr || byCell == nullptr || isOfKind(name, *inPlay) || !isOfKind(name, *byCell))
                {
                    continue;
                }

                _isByCell = true;
                note("The game uses the number of {} for the {} at {}. The editor reads it as the {} at {}.",
                     inQuotes(name), objectTypeName(inPlay->id), placeName(*inPlay), objectTypeName(byCell->id),
                     placeName(*byCell));
            }
        }

        /// <summary>The building of number <paramref name="partId"/> (meantBy), with a note where the game has none of it.</summary>
        EditorObject* objectOf(int32_t partId)
        {
            EditorObject* const object = meantBy(partId);

            if (object != nullptr && !_isByCell && _map.structureInFile(partId) == nullptr)
            {
                note("The script uses building number {}, which the game does not have. The editor reads it as the "
                     "{} at {}.",
                     partId, objectTypeName(object->id), placeName(*object));
            }

            return object;
        }

        /// <summary>
        /// The number a script calls a building by: the number itself, or its place, a block, a vertex and a number on it
        /// (getTerrainObjectPartId). None for another value; no building's for a place off the map.
        /// </summary>
        std::optional<int32_t> partIdOf(std::string_view said) const
        {
            if (const std::optional<int32_t> id = wholeNumberOf(said); id.has_value())
            {
                return *id >= MCFirstStructurePartId ? id : std::nullopt;
            }

            for (const std::string_view form : {"getterrainobjectpartid(?,?)", "getterrainobjectpartid(?,?,?)"})
            {
                if (const auto parts = partsOf(said, form); parts.has_value())
                {
                    std::array<int32_t, 3> place = {};

                    for (size_t i = 0; i < parts->size(); i++)
                    {
                        place[i] = wholeNumberOf((*parts)[i]).value_or(-1);
                    }

                    const auto [block, vertex, number] = place;
                    const int32_t blocks = (_map.maxRow + 1) / MAP_BLOCK_TILES;
                    const bool isPlace = block >= 0 && block < blocks * blocks && vertex >= 0 &&
                                         vertex < MCMapBlockTiles && number >= 0 && number < MCStructurePartIdsPerTile;
                    return isPlace ? MCStructurePartId(block, vertex, number) : 0;
                }
            }

            return std::nullopt;
        }

        /// <summary>
        /// The building a script means by <paramref name="said"/> (partIdOf). None for another value; null where none stands.
        /// </summary>
        std::optional<EditorObject*> buildingOf(std::string_view said)
        {
            const std::optional<int32_t> id = partIdOf(said);
            return id.has_value() ? std::optional(objectOf(*id)) : std::nullopt;
        }

        /// <summary>The script's first time through, its "function init".</summary>
        std::span<const ScriptLine> linesOfInit() const
        {
            const auto first = std::ranges::find(_script.lines, "function init", &ScriptLine::text);
            return std::span(first, std::ranges::find(first, _script.lines.end(), "endfunction", &ScriptLine::text));
        }

        /// <summary>
        /// Reads the script's first time through (its "function init"): the buildings it names, their sides, and what each
        /// control has.
        /// </summary>
        void readBuildings()
        {
            // The control named last, whose buildings the lines after it are about.
            std::string control;

            for (const ScriptLine& line : linesOfInit())
            {
                if (!readName(line, control) && !readSide(line, control) && !readLook(line))
                {
                    readMarker(line);
                }
            }
        }

        /// <summary>"Turret_Control_012273000 = 44680;".</summary>
        bool readName(const ScriptLine& line, std::string& control)
        {
            const size_t equals = line.text.find('=');

            if (equals == std::string::npos || !partsOf(line.text.substr(0, equals), "@").has_value())
            {
                return false;
            }

            const std::optional<EditorObject*> object = buildingOf(std::string_view(line.text).substr(equals + 1));

            if (!object.has_value())
            {
                return false;
            }

            const std::string name = line.text.substr(0, equals);

            if (name == SCRIPT_TARGET)
            {
                return true;
            }

            control = name;

            if (*object == nullptr)
            {
                note("At {}, the script names a building that is not on the map: {}.", _script.placeOf(line),
                     inQuotes(line.said));
                _gone.insert(name);
                return true;
            }

            const size_t building = buildingAt(**object);
            _names[name] = building;

            // The first of two names is its own.
            if (_buildings[building].name.empty())
            {
                _buildings[building].name = line.said.substr(0, line.said.find_first_of(" ="));
            }

            return true;
        }

        /// <summary>The place of <paramref name="object"/> among the buildings the script speaks of, where it is put.</summary>
        size_t buildingAt(EditorObject& object)
        {
            const auto [place, isNew] = _places.try_emplace(&object, _buildings.size());

            if (isNew)
            {
                _buildings.push_back({.name = {}, .object = &object});
            }

            return place->second;
        }

        /// <summary>
        /// Whether the script has named <paramref name="object"/>, or said its side, apart from the control that has it. What it
        /// shows is no sign of that: a turret of a control may have a name for the player too.
        /// </summary>
        bool isOnItsOwn(const EditorObject& object) const
        {
            const auto place = _places.find(&object);
            return place != _places.end() &&
                   (!_buildings[place->second].name.empty() || _buildings[place->second].side.has_value());
        }

        FoundBuilding* named(const std::string& name)
        {
            const auto found = _names.find(name);
            return found != _names.end() ? &_buildings[found->second] : nullptr;
        }

        bool isName(const std::string& word) const { return _names.contains(word) || _gone.contains(word); }

        /// <summary>
        /// "objectChangeSides(Turret_Control_012273000,CLAN);", "Turret_Control_012273000Alignment = CLAN;", and for what
        /// the control named last has, "objectChangeSides(44688,CLAN);".
        /// </summary>
        bool readSide(const ScriptLine& line, const std::string& control)
        {
            constexpr std::string_view Changes = "objectchangesides(";
            constexpr std::string_view Alignment = "alignment=";
            const std::string_view text = line.text;
            const size_t comma = text.rfind(',');
            const size_t alignment = text.find(Alignment);

            if (alignment != std::string_view::npos && isName(line.text.substr(0, alignment)))
            {
                const std::optional<int32_t> side = sideOf(text.substr(alignment + Alignment.size()));

                if (FoundBuilding* building = named(line.text.substr(0, alignment)); building != nullptr)
                {
                    building->alignment = side;
                }

                return side.has_value();
            }

            if (!text.starts_with(Changes) || !text.ends_with(')') || comma == std::string_view::npos)
            {
                return false;
            }

            const std::string what(text.substr(Changes.size(), comma - Changes.size()));
            const std::optional<int32_t> side = sideOf(text.substr(comma + 1, text.size() - comma - 2));

            if (!side.has_value())
            {
                return false;
            }

            if (isName(what))
            {
                if (FoundBuilding* building = named(what); building != nullptr)
                {
                    building->side = side;
                }

                return true;
            }

            const std::optional<EditorObject*> object = buildingOf(what);

            if (!object.has_value())
            {
                return false;
            }

            if (*object == nullptr)
            {
                note("At {}, the script uses a building that is not on the map: {}.", _script.placeOf(line),
                     inQuotes(line.said));
                return true;
            }

            linkOrGive(line, control, **object, *side);
            return true;
        }

        /// <summary>
        /// Gives <paramref name="object"/> to the control named last, if it can have it, and the side the script puts it on.
        /// </summary>
        void linkOrGive(const ScriptLine& line, const std::string& control, EditorObject& object, int32_t side)
        {
            FoundBuilding* const owner = named(control);

            if (isOnItsOwn(object) || owner == nullptr || !ControlLink::givesSide(objectIdClass(owner->object->id)) ||
                !ControlLink::controls(objectIdClass(owner->object->id), objectIdClass(object.id)))
            {
                _buildings[buildingAt(object)].side = side;
                return;
            }

            if (!std::ranges::contains(owner->controlled, &object))
            {
                owner->controlled.push_back(&object);
            }

            if (owner->side.value_or(MCMapSide::Neutral) != side)
            {
                note("{}: {} puts what {} controls on another side than it is on.", _script.placeOf(line),
                     inQuotes(line.said), inQuotes(owner->name));
            }
        }

        /// <summary>
        /// "setBuildingName(Aux_Power,857);", a building's name, and "setAnimation(216752,0,1);", its animation, where the
        /// editor can write them.
        /// </summary>
        bool readLook(const ScriptLine& line)
        {
            constexpr std::string_view Names = "setbuildingname(";
            constexpr std::string_view Moves = "setanimation(";
            // Its type's state in play.
            constexpr std::string_view State = ",0";
            const std::string_view text = line.text;
            const size_t comma = text.rfind(',');
            const bool isLabel = text.starts_with(Names);

            if ((!isLabel && !text.starts_with(Moves)) || !text.ends_with(')') || comma == std::string_view::npos)
            {
                return false;
            }

            const std::string_view value = text.substr(comma + 1, text.size() - comma - 2);
            std::string_view what = text.substr(0, comma);
            what.remove_prefix(isLabel ? Names.size() : Moves.size());

            if (!isLabel && !what.ends_with(State))
            {
                return false;
            }

            if (!isLabel)
            {
                what.remove_suffix(State.size());
            }

            const std::string who(what);
            const FoundBuilding* const known = named(who);
            EditorObject* const object = known != nullptr ? known->object
                                         : isName(who)    ? nullptr
                                                          : buildingOf(who).value_or(nullptr);

            if (object == nullptr)
            {
                return false;
            }

            FoundBuilding& building = _buildings[buildingAt(*object)];

            if (const std::optional<std::string> label = isLabel ? buildingLabelOf(value) : std::nullopt;
                label.has_value() && objectLibrary->hasLabel(object->id))
            {
                building.label = *label;
                return true;
            }

            const std::optional<int32_t> animation = isLabel ? std::nullopt : wholeNumberOf(value);

            if (!animation.has_value() || *animation < 0 || *animation >= objectLibrary->animationsOf(object->id))
            {
                return false;
            }

            building.animation = *animation + 1;
            return true;
        }

        /// <summary>
        /// The names in the map maker's own words, the mission's file's (MCBuildingLabels), by the numbers the game gives the
        /// buildings.
        /// </summary>
        void readLabels()
        {
            const MCBuildingLabelsRead read = MCBuildingLabels::In(_fitText);

            for (const MCBuildingLabel& label : read.Labels)
            {
                EditorObject* const object = _map.structureInFile(label.PartId);
                const std::string name = MCWindows1252::Utf8Of(label.Text);

                if (object != nullptr && objectLibrary->hasLabel(object->id))
                {
                    _buildings[buildingAt(*object)].label = name;
                }
                else
                {
                    note("The mission gives building number {} the name {}, but the editor cannot show a name there. "
                         "Your "
                         "copy will not have it.",
                         label.PartId, inQuotes(name));
                }
            }

            if (!read.IsWhole)
            {
                note("The buildings' names in the mission's file are damaged. Your copy has {}.",
                     read.Labels.empty() ? std::string("none of them")
                                         : std::format("only the first {}", read.Labels.size()));
            }
        }

        /// <summary>
        /// "setObjectivePos(0,-3265.0,3905.0,0.0);", an objective's marker, and "Obj_0_Action_2_Success = TRUE;", one of its
        /// actions that is done from the start.
        /// </summary>
        void readMarker(const ScriptLine& line)
        {
            if (line.text.starts_with("obj_") && line.text.ends_with(FLAG_SET))
            {
                _doneAtStart.insert(line.text.substr(0, line.text.size() - FLAG_SET.size()));
                return;
            }

            const auto parts = partsOf(line.text, "setobjectivepos(?,?,?,0.0)");

            if (!parts.has_value())
            {
                return;
            }

            const std::optional<int32_t> objective = wholeNumberOf((*parts)[0]);
            const std::optional<int32_t> x = wholeNumberOf((*parts)[1]);
            const std::optional<int32_t> y = wholeNumberOf((*parts)[2]);
            const std::optional<MCMapCell> cell = x.has_value() && y.has_value() ? groundAt(*x, *y) : std::nullopt;

            if (!objective.has_value() || !cell.has_value())
            {
                note("At {}, the script puts a marker off the map: {}.", _script.placeOf(line), inQuotes(line.said));
                return;
            }

            _markers[*objective] = *cell;
        }

        /// <summary>What each power station has: "if (isdead(Power_Station_005200000)) then setObjectActive(44680,FALSE);".</summary>
        void readStations(const std::vector<ScriptCheck>& checks)
        {
            for (const ScriptCheck& check : checks)
            {
                const auto name = partsOf(_script.lines[check.line].text, "if(isdead(@))then");
                FoundBuilding* const station = name.has_value() ? named(name->front()) : nullptr;

                if (station != nullptr && objectLibrary->linkClass(station->object->id) == OBJECT_CLASS_POWER_STATION)
                {
                    readStation(*station, check);
                }

                readStations(check.then);
                readStations(check.otherwise);
            }
        }

        void readStation(FoundBuilding& station, const ScriptCheck& check)
        {
            std::vector<EditorObject*> turnedOff;
            size_t others = 0;

            for (const ScriptCheck& off : check.then)
            {
                const auto id = partsOf(_script.lines[off.line].text, "setobjectactive(?,false)");
                EditorObject* const object = id.has_value() ? buildingOf(id->front()).value_or(nullptr) : nullptr;

                if (object == nullptr || std::ranges::contains(turnedOff, object))
                {
                    continue;
                }

                if (ControlLink::controls(OBJECT_CLASS_POWER_STATION, objectIdClass(object->id)))
                {
                    turnedOff.push_back(object);
                }
                else
                {
                    others++;
                }
            }

            // Linked to a control, it turns off what that has too.
            std::set<const EditorObject*> ofItsControls;

            for (const FoundBuilding& control : _buildings)
            {
                if (std::ranges::contains(turnedOff, control.object))
                {
                    ofItsControls.insert(control.controlled.begin(), control.controlled.end());
                }
            }

            for (EditorObject* const object : turnedOff)
            {
                if (!ofItsControls.contains(object) && !std::ranges::contains(station.controlled, object))
                {
                    station.controlled.push_back(object);
                }
            }

            const auto more = std::ranges::count_if(ofItsControls, [&turnedOff](const EditorObject* building)
                                                    { return !std::ranges::contains(turnedOff, building); });

            if (more > 0)
            {
                note("The power station at {} turns off a control, but not all that the control has. Your copy turns "
                     "off {} "
                     "more.",
                     placeName(*station.object), counted(static_cast<size_t>(more), "building", "buildings"));
            }

            if (others > 0)
            {
                note("The power station at {} turns off {} that a power station can't be linked to. Your copy will not "
                     "do "
                     "that.",
                     placeName(*station.object), counted(others, "building", "buildings"));
            }
        }

        /// <summary>Whether the map editor made a building's name up: its type and nine digits.</summary>
        static bool isMadeName(std::string_view name)
        {
            constexpr size_t Digits = 9;
            const size_t last = name.rfind('_');
            return last != std::string_view::npos && name.size() == last + 1 + Digits &&
                   std::ranges::all_of(name.substr(last + 1),
                                       [](char letter) { return letter >= '0' && letter <= '9'; });
        }

        /// <summary>
        /// Whether a name the map editor made up is one it makes for a building as <paramref name="object"/> is.
        /// </summary>
        static bool isOfKind(const std::string& name, const EditorObject& object)
        {
            // A turret no control has: its class has no name. And any building a team is to capture has a bay's.
            constexpr std::string_view Unlinked = "unlinkedturret";
            constexpr std::string_view Captured = "mech_bay";
            std::string own =
                lowerOf(static_cast<const char*>(ObjectLibrary::className(objectLibrary->linkClass(object.id))));
            std::ranges::replace(own, ' ', '_');
            const std::string said = lowerOf(name.substr(0, name.rfind('_')));
            return said == Captured || said == (own.empty() ? Unlinked : own);
        }

        /// <summary>
        /// Says so when the script's name for <paramref name="building"/> is of another kind than the building's own, so that
        /// the map editor can't give it the part the script does.
        /// </summary>
        void checkKind(const FoundBuilding& building)
        {
            if (isMadeName(building.name) && !isOfKind(building.name, *building.object))
            {
                note("The script uses the {} at {} as a different type of building, {}. The editor cannot read what it "
                     "controls or does.",
                     objectTypeName(building.object->id), placeName(*building.object), inQuotes(building.name));
            }
        }

        /// <summary>Puts the buildings' names, sides and links on the map.</summary>
        void placeBuildings()
        {
            for (const FoundBuilding& building : _buildings)
            {
                EditorObject& object = *building.object;

                if (!isMadeName(building.name) && !building.name.empty() &&
                    building.name.size() <= MCMissionLimit::Name)
                {
                    object.name = building.name;
                }

                checkKind(building);
                object.label = building.label;
                object.animation = building.animation;
                object.side = building.side.value_or(building.alignment.value_or(object.side));

                if (building.alignment.value_or(object.side) != object.side)
                {
                    note("The script puts the {} at {} on two sides, {} and {}. Your copy uses {}.",
                         objectTypeName(object.id), placeName(object), sideInSentence(object.side),
                         sideInSentence(*building.alignment), sideInSentence(object.side));
                    _noted.emplace("function init", std::format("#{}.alignment", _map.objectPartId(object)));
                }
            }

            for (const FoundBuilding& building : _buildings)
            {
                if (building.controlled.empty())
                {
                    continue;
                }

                linkBuildings(_map, *building.object, building.controlled);
            }
        }

        static std::string placeName(const MCMapCell& cell) { return std::format("[{}, {}]", cell.Col, cell.Row); }

        static std::string placeName(const EditorObject& object)
        {
            return placeName(MCMapCell{.Col = object.cellCol, .Row = object.cellRow});
        }

        /// <summary>The mission's units, from its .fit's [Parts], with their orders.</summary>
        void readUnits()
        {
            const int32_t count = _fit.whole(PARTS_BLOCK, "NumParts");
            const auto kept = static_cast<size_t>(limited(count, 0, MOST_UNITS, "The number of units"));

            if (kept == 0)
            {
                return;
            }

            readGroups(kept);
            readEntries();
            std::vector<MoverObject*> units;

            for (size_t unit = 0; unit < kept; unit++)
            {
                units.push_back(readUnit(static_cast<int32_t>(unit) + 1));
            }

            readAllOrders(units);
            notePutBeside();

            if (_unitsMoved > 0)
            {
                note("The editor moved {} to the nearest cell and direction.", counted(_unitsMoved, "unit", "units"));
            }
        }

        /// <summary>Says which units are beside the places the map gives them: another is there, or none can stand there.</summary>
        void notePutBeside()
        {
            if (_putBeside.size() > PIECES_NAMED)
            {
                const auto& [unit, from, to] = _putBeside.front();
                note("{} units had no free place. The editor moved each to a near one. The first is {}, from {} to {}.",
                     _putBeside.size(), unit, from, to);
                return;
            }

            for (const auto& [unit, from, to] : _putBeside)
            {
                note("{} had no free place at {}. The editor moved it to {}.", unit, from, to);
            }
        }

        /// <summary>
        /// The orders of <paramref name="units"/>, null for one that isn't on the map, from the file the mission's .fit names.
        /// </summary>
        void readAllOrders(const std::vector<MoverObject*>& units)
        {
            const std::string file = _fit.find(WARRIORS_BLOCK, "BrainParameterFile").value_or(_finished.Mission);
            const std::optional<std::string> text = gameTextOf(_read, WARRIORS_FOLDER, file, FIT_EXTENSION);

            if (!text.has_value())
            {
                note("The file with the units' orders, {}, is missing. The units have no orders here.", inQuotes(file));
                return;
            }

            _orders = FitText(*text);
            const std::map<int32_t, std::string> ordersOf = ordersByUnit(*text);

            for (size_t unit = 0; unit < units.size(); unit++)
            {
                if (units[unit] != nullptr)
                {
                    const auto warrior = static_cast<int32_t>(unit) + 1;
                    const auto own = ordersOf.find(warrior);
                    readOrders(*units[unit], own != ordersOf.end() ? own->second : std::string(), warrior);
                }
            }

            for (const auto& [brain, given] : _ownBrains)
            {
                // By its first line: a map maker's own may be named as a save's is.
                const std::optional<std::string> script = gameTextOf(_read, WARRIORS_FOLDER, brain, SCRIPT_EXTENSION);

                if (script.has_value() && script->starts_with(MCOrdersScriptMark))
                {
                    note("The orders of {} are in a script that the editor made, {}. The editor cannot read it back, "
                         "so they have no orders here.",
                         counted(given, "unit", "units"), inQuotes(brain));
                    continue;
                }

                note("The orders of {} are in a hand-written script, {}. The editor cannot read it, so they have no "
                     "orders here.",
                     counted(given, "unit", "units"), inQuotes(brain));
            }
        }

        /// <summary>
        /// The parts of the orders' file <paramref name="text"/> about each unit, "[Warrior3]" and "[Warrior3Cell0]", as files
        /// of their own: the reading of one looks through all it is given for each value.
        /// </summary>
        static std::map<int32_t, std::string> ordersByUnit(const std::string& text)
        {
            constexpr std::string_view Header = "[Warrior";
            std::map<int32_t, std::string> orders;
            std::string* own = nullptr;
            std::istringstream lines(text);

            for (std::string line; std::getline(lines, line);)
            {
                if (const size_t at = line.find(Header); at != std::string::npos)
                {
                    int32_t warrior = 0;
                    std::from_chars(line.data() + at + Header.size(), line.data() + line.size(), warrior);
                    own = &orders.try_emplace(warrior, "FITini\n").first->second;
                }
                else if (line.starts_with('['))
                {
                    own = nullptr;
                }

                if (own != nullptr)
                {
                    own->append(line).append("\n");
                }
            }

            for (std::string& unit : orders | std::views::values)
            {
                unit += "FITend\n\n";
            }

            return orders;
        }

        /// <summary>
        /// Reads each unit's group and place in it, "[Commander2Group:0] l[12] Mates = 1, 2, 0, ...": a script numbers the
        /// units by them.
        /// </summary>
        void readGroups(size_t units)
        {
            _slots.assign(units, {.Side = MCMapSide::Team1, .Group = -1, .Role = 0});

            for (const int32_t side : {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third})
            {
                for (int32_t group = 0; group < MCUnitGroups; group++)
                {
                    const std::string block =
                        std::format("Commander{}Group:{}", MCMissionUnitCommander(side, true), group);
                    std::istringstream mates(_fit.find(block, "Mates").value_or(std::string()));
                    std::string mate;

                    for (int32_t role = 0; role < MCUnitGroupSize && std::getline(mates, mate, ','); role++)
                    {
                        std::erase(mate, ' ');
                        const int32_t part = wholeNumberOf(mate).value_or(0);

                        if (part > 0 && static_cast<size_t>(part) <= units)
                        {
                            _slots[static_cast<size_t>(part) - 1] = {.Side = side, .Group = group, .Role = role};
                        }
                    }
                }
            }
        }

        /// <summary>
        /// Reads when the script brings units in, by their numbers: "objectCreate(676); UnitsIn_180 = TRUE;" for those
        /// that come in after three minutes.
        /// </summary>
        void readEntries()
        {
            std::vector<int32_t> created;

            for (const ScriptLine& line : _script.lines)
            {
                if (const auto id = partsOf(line.text, "objectcreate(?)"); id.has_value())
                {
                    created.push_back(wholeNumberOf(id->front()).value_or(-1));
                    continue;
                }

                if (const auto time = partsOf(line.text, "unitsin_?=true"); time.has_value())
                {
                    for (const int32_t id : created)
                    {
                        _entries[id] = wholeNumberOf(time->front()).value_or(MCUnitEntry::OutOfPlay);
                    }
                }

                created.clear();
            }
        }

        MoverObject* readUnit(int32_t part)
        {
            const std::string block = std::format("Part{}", part);
            const std::string profile = _fit.find(block, "ObjectProfile").value_or(std::string());
            const std::optional<UnitOfProfile> equipped = equippedUnitOf(profile);
            const std::optional<MCMapCell> cell = placeIn(block);

            if (!cell.has_value())
            {
                note("Unit {} ({}) is not on the map.", part, inQuotes(profile));
                return nullptr;
            }

            std::unique_ptr<MoverObject> unit = unitOf(equipped.has_value() ? equipped->stock : profile, *cell, block);

            if (unit == nullptr)
            {
                note("Unit {} has a type that the editor does not have, {}.", part, inQuotes(profile));
                return nullptr;
            }

            // Another's escort knows it by them.
            const MCUnitSlot& slot = _slots[static_cast<size_t>(part) - 1];
            unit->forceGroup = slot.Group;
            unit->role = slot.Role;
            readPilot(*unit, _fit.whole(block, "Pilot", part));

            if (equipped.has_value())
            {
                unit->equipment = equipped->equipment;
            }

            if (_fit.whole(block, "Exists", 1) == 0)
            {
                unit->entryTime = entryOf(part);
            }
            else if (_fit.whole(block, "Active", 1) == 0)
            {
                unit->entryTime = MCUnitEntry::Asleep;
            }

            if (!addNear(*unit))
            {
                note("Unit {} ({}) has no free place near {}. The editor left it out.", part, inQuotes(profile),
                     placeName(*cell));
                return nullptr;
            }

            if (unit->cellCol != cell->Col || unit->cellRow != cell->Row)
            {
                _putBeside.push_back({.unit = std::format("unit {} ({})", part, inQuotes(profile)),
                                      .from = placeName(*cell),
                                      .to = placeName(*unit)});
            }

            return unit.release();
        }

        /// <summary>
        /// Puts <paramref name="unit"/> on its cell or, where the map doesn't take it (a second wave's unit starts where one
        /// of the first stands), on the nearest that does.
        /// </summary>
        bool addNear(MoverObject& unit)
        {
            constexpr int32_t Furthest = 8;
            const MCMapCell at{.Col = unit.cellCol, .Row = unit.cellRow};
            std::vector<MCMapCell> cells;

            for (int32_t col = -Furthest; col <= Furthest; col++)
            {
                for (int32_t row = -Furthest; row <= Furthest; row++)
                {
                    cells.push_back({.Col = col, .Row = row});
                }
            }

            std::ranges::stable_sort(cells, {},
                                     [](const MCMapCell& cell) { return cell.Col * cell.Col + cell.Row * cell.Row; });
            return std::ranges::any_of(cells,
                                       [&](const MCMapCell& cell)
                                       {
                                           unit.cellCol = at.Col + cell.Col;
                                           unit.cellRow = at.Row + cell.Row;
                                           return _map.isCellInGrid(unit.cellCol, unit.cellRow) && _map.addMover(&unit);
                                       });
        }

        /// <summary>
        /// The unit of a profile of the mission's own, "x3k09ab1", by its file: which it is, and its equipment. None for one
        /// of the game's, and for a file no save writes. Units with the same equipment have the same file, read once.
        /// </summary>
        std::optional<UnitOfProfile> equippedUnitOf(const std::string& profile)
        {
            if (isGameProfile(profile))
            {
                return std::nullopt;
            }

            const auto [known, isNew] = _equipped.try_emplace(lowerOf(profile));

            if (isNew)
            {
                known->second = readEquippedUnit(profile);
            }

            return known->second;
        }

        std::optional<UnitOfProfile> readEquippedUnit(const std::string& profile)
        {
            const std::optional<std::string> file = gameTextOf(_read, PROFILES_FOLDER, profile, FIT_EXTENSION);

            if (!file.has_value())
            {
                return std::nullopt;
            }

            if (!_stock.has_value())
            {
                _stock.emplace();
            }

            return unitOfProfile(*_stock, *file);
        }

        /// <summary>Whether <paramref name="profile"/> is a 'Mech's or a vehicle's of the game's, by its first letters.</summary>
        static bool isGameProfile(std::string_view profile)
        {
            const std::string kind = lowerOf(profile.substr(0, PROFILE_PREFIX_SIZE));
            return kind == MECH_PREFIX || kind == VEHICLE_PREFIX;
        }

        /// <summary>
        /// A unit of <paramref name="profile"/>: "PM207100" is a mech, its type and variant (1 A, 4 W, 3 J), "PV21300" a
        /// vehicle.
        /// </summary>
        std::unique_ptr<MoverObject> unitOf(const std::string& profile, const MCMapCell& cell, const std::string& block)
        {
            constexpr size_t PrefixSize = PROFILE_PREFIX_SIZE;
            constexpr size_t VariantDigit = 3;
            constexpr std::string_view VariantDigits = "143";
            constexpr int32_t WholeTurn = 360;
            constexpr int32_t QuarterTurn = 90;
            const std::optional<int32_t> type = profile.size() > PrefixSize
                                                    ? wholeNumberOf(std::string_view(profile).substr(PrefixSize))
                                                    : std::nullopt;

            if (!type.has_value() || *type <= 0 || !isGameProfile(profile))
            {
                return nullptr;
            }

            const int32_t turned = _fit.whole(block, "Rotation") % WholeTurn;
            const int32_t rotation = turned < 0 ? turned + WholeTurn : turned;
            // The frames face 45, 135, 225 and 315 degrees.
            const int32_t facing = rotation / QuarterTurn;
            const uint32_t frame = objectLibrary->findMoverFrame(*type, facing * QuarterTurn + QuarterTurn / 2);
            const bool isMech = lowerOf(profile).starts_with(MECH_PREFIX);

            // Every kind of unit is looked for: a mech's number is none for a vehicle.
            if (frame == ObjectLibrary::NoFrame || (objectIdClass(frame) == OBJECT_CLASS_MECH) != isMech ||
                (isMech && profile.size() <= PrefixSize + VariantDigit))
            {
                return nullptr;
            }

            int32_t x = 0;
            int32_t y = 0;
            _map.cellToWorld(cell.Col, cell.Row, &x, &y);

            if (rotation % QuarterTurn != QuarterTurn / 2 || _fit.whole(block, "PositionX") != x ||
                _fit.whole(block, "PositionY") != y)
            {
                _unitsMoved++;
            }

            const int32_t side = sideOfTeam(_fit.whole(block, "TeamID"));

            if (!isMech)
            {
                return std::make_unique<VehicleObject>(frame, cell.Col, cell.Row, side);
            }

            const size_t variant = VariantDigits.find(profile[PrefixSize + VariantDigit]);
            return std::make_unique<MechObject>(frame, cell.Col, cell.Row, side,
                                                variant != std::string_view::npos ? static_cast<int32_t>(variant) : 0);
        }

        static int32_t sideOfTeam(int32_t team)
        {
            for (const int32_t side : {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third})
            {
                if (MCMatchUnitTeam(side) == team)
                {
                    return side;
                }
            }

            return MCMapSide::Third;
        }

        /// <summary>The pilot of warrior <paramref name="warrior"/>, "PMW00025": its number in the editor's database.</summary>
        void readPilot(MoverObject& unit, int32_t warrior)
        {
            constexpr std::string_view Prefix = "pmw";
            const std::string profile = _fit.find(std::format("Warrior{}", warrior), "Profile").value_or(std::string());
            const std::string lower = lowerOf(profile);
            const std::optional<int32_t> pilot =
                lower.starts_with(Prefix) ? wholeNumberOf(std::string_view(lower).substr(Prefix.size())) : std::nullopt;

            try
            {
                PilotRecord pilots(&_database);
                pilots.Open(dbOpenDynaset, nullptr, 0);
                CString filter;
                filter.Format("[MWID] = %ld", static_cast<long>(pilot.value_or(-1)));

                if (pilots.FindFirst(filter))
                {
                    unit.setPilot(_database, *pilot);
                    return;
                }
            }
            catch (DaoException* e)
            {
                e->Delete();
            }

            note("The editor does not have the pilot {}.", inQuotes(profile));
        }

        /// <summary>
        /// When unit <paramref name="part"/>, not in play from the start, comes in: the time the script's own check has, or
        /// none, when the map maker's script brings it in.
        /// </summary>
        int32_t entryOf(int32_t part) const
        {
            const int32_t id = MCUnitPartIds(_slots, true)[static_cast<size_t>(part) - 1];
            const auto entry = _entries.find(id);
            const bool isTimed = entry != _entries.end() && entry->second > 0 && entry->second <= MCUnitEntry::Latest;
            return isTimed ? entry->second : MCUnitEntry::OutOfPlay;
        }

        void readOrders(MoverObject& unit, const std::string& text, int32_t warrior)
        {
            const std::string brain = _fit.find(std::format("Warrior{}", warrior), "Brain").value_or(std::string());
            std::istringstream orders(text);
            std::unique_ptr<UnitBrain> read(readBrain(brain.c_str(), orders, _map, warrior));

            if (read == nullptr)
            {
                if (std::ranges::any_of(BRAIN_NAMES,
                                        [&brain](const char* name) { return lowerOf(name) == lowerOf(brain); }))
                {
                    note("The editor cannot read unit {}'s orders, {}. The unit has no orders here.", warrior,
                         inQuotes(brain));
                }
                else
                {
                    _ownBrains[brain]++;
                }

                read.reset(createBrain(BRAIN_NULL));
            }

            if (read->type == BRAIN_GUARD)
            {
                findGuarded(static_cast<GuardBrain&>(*read), warrior);
            }

            if (const TargetParameter* const target = read->target(); target != nullptr && !target->isSet())
            {
                note("The target of unit {}'s orders, {}, is not on the map. The orders have no target here.", warrior,
                     inQuotes(brain));
            }

            delete unit.brain;
            unit.brain = read.release();
        }

        /// <summary>The building a guard has by its number in the map's file; the orders' own reading counts as a save does.</summary>
        void findGuarded(GuardBrain& guard, int32_t warrior)
        {
            TargetParameter& target = guard.structure;
            const int32_t number = _orders.whole(std::format("Warrior{}Static0", warrior), "Value");
            const EditorObject* const object = objectOf(number);
            target.reset();

            if (object != nullptr)
            {
                target.objectId = static_cast<int32_t>(object->id);
                target.cellCol = object->cellCol;
                target.cellRow = object->cellRow;
            }
        }

        /// <summary>Whether <paramref name="checks"/> only send a message: "sendMessage(3,0); handleMessage;".</summary>
        static bool onlySends(const MissionScript& script, const std::vector<ScriptCheck>& checks)
        {
            return std::ranges::all_of(checks,
                                       [&script](const ScriptCheck& check)
                                       {
                                           const std::string& text = script.lines[check.line].text;
                                           return text == "handlemessage" ||
                                                  partsOf(text, "sendmessage(?,0)").has_value();
                                       });
        }

        /// <summary>The script's check of objective <paramref name="objective"/>, while it isn't decided.</summary>
        static const ScriptCheck* checkOf(const MissionScript& script, const std::vector<ScriptCheck>& checks,
                                          int32_t objective)
        {
            const std::string text = std::format("if(checkobjectivestatus({})==incomplete)then", objective);

            for (const ScriptCheck& check : checks)
            {
                if (script.lines[check.line].text == text && !onlySends(script, check.then))
                {
                    return &check;
                }

                for (const std::vector<ScriptCheck>* const inside : {&check.then, &check.otherwise})
                {
                    if (const ScriptCheck* found = checkOf(script, *inside, objective); found != nullptr)
                    {
                        return found;
                    }
                }
            }

            return nullptr;
        }

        void readObjectives(const std::vector<ScriptCheck>& checks)
        {
            const int32_t count =
                limited(_fit.whole(OBJECTIVES_BLOCK, "NumObjectives"), 0, MOST_OBJECTIVES, "The number of objectives");
            const int32_t team1Count = limited(_fit.whole(OBJECTIVES_BLOCK, "NumInnerSphereObjectives", count), 0,
                                               count, "The number of team 1's objectives");

            _objectives.assign(static_cast<size_t>(count), {});
            bool isPreviousRead = false;

            for (int32_t objective = 0; objective < count; objective++)
            {
                const size_t team = objective < team1Count ? 0 : 1;
                const std::string block = std::format("Objective{}", objective);
                const std::string name = _fit.find(block, "Name").value_or(std::string());
                const bool isPrimary = _fit.whole(block, "Type") == 0;
                _primaries[team] += isPrimary ? 1 : 0;
                const ScriptCheck* const check = checkOf(_script, checks, objective);
                const int32_t first = team == 0 ? 0 : team1Count;
                std::unique_ptr<Objective> read =
                    check != nullptr ? readObjective(*check, team, objective, objective > first) : nullptr;

                // Without the one it waits for, it would wait for the one before that.
                if (read != nullptr && read->afterLastAction != 0 && !isPreviousRead)
                {
                    _notUnderstood =
                        std::format("it waits for objective {}, which the editor cannot read", objective - first);
                    read.reset();
                }

                isPreviousRead = read != nullptr;

                if (read == nullptr)
                {
                    note("The editor cannot read {}'s objective {}, {}: {}. Your copy will not have it.",
                         sideName(TEAM_WORDS[team].side), objective - first + 1, inQuotes(name),
                         _notUnderstood.empty() ? std::string("the script checks it in its own way") : _notUnderstood);
                    _markers.erase(objective);
                    _result.IsScriptLost = true;
                    continue;
                }

                if (!name.empty())
                {
                    read->name = cut(name, MCMissionLimit::Objective,
                                     std::format("The text of {}'s objective {}", sideName(TEAM_WORDS[team].side),
                                                 objective - first + 1))
                                     .c_str();
                }

                read->primary = isPrimary;
                _map.addObjective(read.release());
                _objectives[static_cast<size_t>(objective)] =
                    _put[team] < MCMissionLimit::Objectives ? objectiveName(team, _put[team]) : std::string();
                _put[team]++;
            }

            for (const auto& [objective, marker] : _markers)
            {
                note("Objective {} has a marker at {}, but no target. Your copy will not have the marker.",
                     objective + 1, placeName(marker));
            }
        }

        /// <summary>
        /// The objective <paramref name="check"/> resolves; null when it does something else, which
        /// <see cref="_notUnderstood"/> then says.
        /// </summary>
        std::unique_ptr<Objective> readObjective(const ScriptCheck& check, size_t team, int32_t number,
                                                 bool hasPrevious)
        {
            ScriptValues values;
            std::vector<FoundAction> actions;
            _notUnderstood.clear();

            const auto isUnknown = [this](const ScriptCheck& unknown)
            {
                const ScriptLine& line = _script.lines[unknown.line];
                _notUnderstood = std::format("{} says {}", _script.placeOf(line), inQuotes(line.said));
                return nullptr;
            };

            for (const ScriptCheck& part : check.then)
            {
                const std::string& text = _script.lines[part.line].text;

                if (readValue(text, values))
                {
                    continue;
                }

                // All of its targets' flags: "if ((Obj_0_Action_1_Success) AND (Obj_0_Action_2_Success)) then".
                if (text.starts_with(
                        std::format("if((obj_{}_action_1_success)and(obj_{}_action_2_success)", number, number)) &&
                    onlySends(_script, part.then) && part.otherwise.empty())
                {
                    continue;
                }

                std::optional<FoundAction> action = actionOf(part, values, TEAM_WORDS[team], number, hasPrevious);

                // Of those without a building, the map editor's have one; all its buildings have one time limit and wait.
                const bool isAnother = !actions.empty() && action.has_value() &&
                                       (actions.front().kind != action->kind || action->target == nullptr ||
                                        actions.front().timeLimit != action->timeLimit ||
                                        actions.front().afterPrevious != action->afterPrevious);

                if (!action.has_value() || isAnother || actions.size() == MCMissionLimit::Targets)
                {
                    return isUnknown(part);
                }

                actions.push_back(*action);
            }

            if (actions.empty())
            {
                return isUnknown(check);
            }

            return objectiveOf(actions, team, number);
        }

        /// <summary>"x = 44680;", "x = getTerrainObjectPartID(26,326);", "aPoint[0] = 128;".</summary>
        bool readValue(std::string_view text, ScriptValues& values)
        {
            constexpr std::string_view Target = "x=";

            if (const auto x = partsOf(text, "x=?"); x.has_value())
            {
                values.x = wholeNumberOf(x->front());
                return true;
            }

            if (const auto building = text.starts_with(Target) ? buildingOf(text.substr(Target.size())) : std::nullopt;
                building.has_value())
            {
                values.x = *building != nullptr ? std::optional(_map.objectPartId(**building)) : std::nullopt;
                return true;
            }

            const auto point = partsOf(text, "apoint[?]=?");
            const std::optional<int32_t> index = point.has_value() ? wholeNumberOf(point->front()) : std::nullopt;

            if (!index.has_value() || *index < 0 || static_cast<size_t>(*index) >= values.point.size())
            {
                return false;
            }

            values.point[static_cast<size_t>(*index)] = wholeNumberOf(point->back());
            return true;
        }

        /// <summary>
        /// A check of what is left of one without its first condition: "(isDead(x)))then" is "if(isDead(x))then", and of two
        /// or more, "(...)and(...))then", "if((...)and(...))then".
        /// </summary>
        static std::string withoutParentheses(const std::string& rest)
        {
            constexpr std::string_view End = "))then";
            int32_t open = 0;
            size_t close = 0;

            do
            {
                open += rest[close] == '(' ? 1 : rest[close] == ')' ? -1 : 0;
                close++;
            } while (close < rest.size() && open > 0);

            const bool isOne = rest.starts_with('(') && rest.ends_with(End) && close + End.size() - 1 == rest.size();
            return isOne ? "if" + rest.substr(0, close) + "then" : "if(" + rest;
        }

        /// <summary>
        /// The time limit of its own by which <paramref name="ends"/>, the check at the end of an objective, asks for the
        /// time, "gametime>600": in seconds, and the check is made the one without, "gettimeleft==0.0". 0 for one without.
        /// </summary>
        static int32_t takeTimeLimit(std::string& ends)
        {
            constexpr std::string_view Time = "gametime>";
            const size_t at = ends.find(Time);

            if (at == std::string::npos)
            {
                return 0;
            }

            const size_t start = at + Time.size();
            const size_t end = (std::min)(ends.find_first_not_of("0123456789.", start), ends.size());
            const int32_t limit = wholeNumberOf(std::string_view(ends).substr(start, end - start)).value_or(0);

            if (limit > 0)
            {
                ends.replace(at, end - at, TIME_IS_UP);
            }

            return (std::max)(limit, 0);
        }

        /// <summary>What a script's messages make of an objective.</summary>
        enum class Outcome
        {
            /// <summary>None of them says: it is one of its buildings'.</summary>
            Unsaid,
            Won,
            Lost,
            /// <summary>Neither, or both.</summary>
            Unknown
        };

        /// <summary>
        /// What the messages of <paramref name="sends"/> make of objective <paramref name="objective"/>:
        /// "SetObjectiveStatus(0,FAILED);" in one's case of handleMessage.
        /// </summary>
        Outcome outcomeOf(const std::vector<ScriptCheck>& sends, int32_t objective) const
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
        /// What a check of <paramref name="team"/>'s objective <paramref name="objective"/> asks: a condition, what it does,
        /// and "else" the one it fails by; none for any the map editor doesn't write.
        /// </summary>
        std::optional<FoundAction> actionOf(const ScriptCheck& check, const ScriptValues& values, const TeamWords& team,
                                            int32_t objective, bool hasPrevious)
        {
            if (check.otherwise.size() != 1 || !check.otherwise.front().otherwise.empty() ||
                !onlySends(_script, check.then) || !onlySends(_script, check.otherwise.front().then))
            {
                return std::nullopt;
            }

            const Outcome outcome = outcomeOf(check.then, objective);

            if (outcome == Outcome::Unknown || outcomeOf(check.otherwise.front().then, objective) == Outcome::Unknown)
            {
                return std::nullopt;
            }

            std::string asks = _script.lines[check.line].text;
            std::string fails = _script.lines[check.otherwise.front().line].text;
            FoundAction action;
            action.timeLimit = takeTimeLimit(fails);

            // "if ((Obj_1_Action_1_Success) AND (" ... ")) then" after the objective's marker, which the 1998 editor wrote
            // first and is done from the start: at any time, whatever "Complete Previous" was meant to do.
            constexpr std::string_view Before = "if((";
            constexpr std::string_view After = ")and";

            for (size_t close = asks.find(After);
                 asks.starts_with(Before) && close != std::string::npos &&
                 _doneAtStart.contains(asks.substr(Before.size(), close - Before.size()));
                 close = asks.find(After))
            {
                asks = withoutParentheses(asks.substr(close + After.size()));
            }

            // What ends it besides the time: the one before being decided, or the enemy's force being dead.
            const auto endsWith = [&fails](std::string_view flag)
            { return fails == std::format("if(({})or({}))then", TIME_IS_UP, flag); };
            const std::string decided = std::format("objective_{}_decided", objective - 1);
            const bool endsWithPrevious = hasPrevious && endsWith(decided);

            // "if ((Objective_0_Decided) AND (" ... ")) then": once the one before is.
            if (const std::string after = std::format("if(({})and", decided); hasPrevious && asks.starts_with(after))
            {
                action.afterPrevious = true;
                asks = withoutParentheses(asks.substr(after.size()));
                fails = endsWithPrevious ? std::string(TIME_OUT) : fails;
            }

            // A building to guard with a time limit of its own is asked for as one to destroy is, but is lost by it.
            const bool isLost = action.timeLimit > 0 && fails == TIME_OUT && outcome == Outcome::Lost;

            if (!action.afterPrevious && (isLost || endsWithPrevious || endsWith(team.enemyDead)))
            {
                action.afterPrevious = endsWithPrevious;
                return isKeepingAsked(asks, values, team, action) ? std::optional(action) : std::nullopt;
            }

            return isAreaAsked(asks, fails, values, team, action) ||
                           isBuildingAsked(asks, fails, values, team, action) ||
                           (fails == TIME_OUT && isForceAsked(asks, team, action))
                       ? std::optional(action)
                       : std::nullopt;
        }

        bool isAreaAsked(std::string_view asks, std::string_view fails, const ScriptValues& values,
                         const TeamWords& team, FoundAction& action) const
        {
            if (fails != TIME_OUT || !values.point[0].has_value() || !values.point[1].has_value() ||
                values.point[2] != std::optional(0))
            {
                return false;
            }

            const std::string anyone = std::format("distancetoposition({},apoint)<?", team.force);
            const std::string all = std::format("iswithinarea({},apoint,?)", team.force);
            const std::string alone = std::format("if(({})and(not inhotspot({},?,?,?)))then", all, team.enemyForce);
            std::optional<std::vector<std::string>> parts = partsOf(asks, "if(" + anyone + ")then");
            action.allUnits = !parts.has_value();
            parts = action.allUnits ? partsOf(asks, "if(" + all + ")then") : parts;
            action.clearOfEnemies = !parts.has_value();

            if (!parts.has_value())
            {
                parts = partsOf(asks, alone);

                if (!parts.has_value() || wholeNumberOf((*parts)[1]) != values.point[0] ||
                    wholeNumberOf((*parts)[2]) != values.point[1])
                {
                    return false;
                }
            }

            const std::optional<int32_t> radius = wholeNumberOf(parts->front());
            constexpr int32_t EnemiesAway = 2;

            if (!radius.has_value() || *radius < 1 || *radius > MCMissionLimit::AreaRadius ||
                (action.clearOfEnemies && wholeNumberOf(parts->back()) != std::optional(*radius * EnemiesAway)))
            {
                return false;
            }

            if (!groundAt(*values.point[0], *values.point[1]).has_value())
            {
                return false;
            }

            action.kind = MCObjectiveKind::MoveToArea;
            action.x = *values.point[0];
            action.y = *values.point[1];
            action.radius = *radius;
            return true;
        }

        /// <summary>What a team has to keep to the end: a building that stands, or enemies that don't leave.</summary>
        bool isKeepingAsked(std::string_view asks, const ScriptValues& values, const TeamWords& team,
                            FoundAction& action)
        {
            if (asks == IS_DEAD)
            {
                action.kind = MCObjectiveKind::GuardBuildings;
                return aimAtBuilding(values, action);
            }

            action.kind = MCObjectiveKind::KeepEnemies;
            const auto gone = partsOf(asks, std::format("if(numwithdrawn({})>=?)then", team.enemyForce));
            return gone.has_value() && takeNumber(gone->front(), action);
        }

        /// <summary>Whether the enemy's force is asked for: all of it dead, or so many, with those that withdrew or without.</summary>
        static bool isForceAsked(std::string_view asks, const TeamWords& team, FoundAction& action)
        {
            for (const auto& [all, some, withdrawnCount] :
                 {std::tuple("if(isdead({0}))then", "if(numdead({0})>=?)then", false),
                  std::tuple("if(isdeadorfled({0}))then", "if(numdead({0})+numwithdrawn({0})>=?)then", true)})
            {
                action.withdrawnCount = withdrawnCount;

                if (asks == std::vformat(all, std::make_format_args(team.enemyForce)))
                {
                    action.kind = MCObjectiveKind::DestroyAll;
                    return true;
                }

                if (const auto number = partsOf(asks, std::vformat(some, std::make_format_args(team.enemyForce)));
                    number.has_value())
                {
                    action.kind = MCObjectiveKind::DestroyEnemies;
                    return takeNumber(number->front(), action);
                }
            }

            return false;
        }

        /// <summary>Takes how many enemies <paramref name="said"/> says; false for more or fewer than a mission's text can.</summary>
        static bool takeNumber(std::string_view said, FoundAction& action)
        {
            action.number = wholeNumberOf(said).value_or(0);
            return action.number >= 1 && action.number <= MCMissionLimit::ForceUnits;
        }

        bool isBuildingAsked(std::string_view asks, std::string_view fails, const ScriptValues& values,
                             const TeamWords& team, FoundAction& action)
        {
            if (asks == IS_DEAD && fails == TIME_OUT)
            {
                action.kind = MCObjectiveKind::DestroyBuildings;
            }
            else if (asks == std::format("if((iscaptured(x)==1)and(objectside(x)=={}))then", team.sideWord) &&
                     fails == std::format("if(({})or(getobjectdamage(x)>99))then", TIME_IS_UP))
            {
                action.kind = MCObjectiveKind::CaptureBuildings;
            }
            else
            {
                return false;
            }

            return aimAtBuilding(values, action);
        }

        /// <summary>Makes <paramref name="action"/> about the building the lines before it name; false where none is there.</summary>
        bool aimAtBuilding(const ScriptValues& values, FoundAction& action)
        {
            action.target = values.x.has_value() ? objectOf(*values.x) : nullptr;
            return action.target != nullptr;
        }

        /// <summary>The objective of <paramref name="actions"/>, with its marker if the script places it there.</summary>
        std::unique_ptr<Objective> objectiveOf(const std::vector<FoundAction>& actions, size_t team, int32_t number)
        {
            const FoundAction& first = actions.front();
            auto objective = std::make_unique<Objective>(static_cast<int32_t>(first.kind));
            objective->side = TEAM_WORDS[team].side;
            objective->afterLastAction = first.afterPrevious ? 1 : 0;
            // One enemy that leaves is what the kind asks without a number.
            const bool isNumberless = first.kind == MCObjectiveKind::KeepEnemies && first.number == 1;
            objective->count = isNumberless ? 0 : first.number;
            objective->withdrawnCount = first.withdrawnCount;

            if (first.timeLimit > 0)
            {
                objective->timeLimit = timeKept(first.timeLimit, MCMissionLimit::ObjectiveMinutesLeast,
                                                std::format("Objective {}'s time limit", number + 1));
            }

            if (first.kind == MCObjectiveKind::MoveToArea)
            {
                auto& area = static_cast<AreaParameter&>(*objective->parameters[0]);
                area.x = first.x;
                area.y = first.y;
                area.radius = first.radius;
                area.who = first.allUnits ? MCObjectiveMover::AllUnits : MCObjectiveMover::OneUnit;
                area.clearOfEnemies = first.clearOfEnemies;
            }

            for (size_t i = 0; i < actions.size() && first.target != nullptr; i++)
            {
                auto& target = static_cast<TargetParameter&>(*objective->parameters[i]);
                target.cellCol = actions[i].target->cellCol;
                target.cellRow = actions[i].target->cellRow;
                target.objectId = static_cast<int32_t>(actions[i].target->id);
            }

            int32_t x = 0;
            int32_t y = 0;

            const auto marker = _markers.find(number);

            if (marker != _markers.end() && objective->parameters[0] != nullptr &&
                objective->parameters[0]->getPosition(&x, &y, _map))
            {
                const MCMapCell asked = marker->second;
                const MCMapCell target = cellAt(x, y);
                objective->hasMarker = true;
                _markers.erase(marker);

                // The 1998 editor put it on the cell before a building's.
                if (std::abs(asked.Col - target.Col) > 1 || std::abs(asked.Row - target.Row) > 1)
                {
                    note("Objective {}'s marker is at {}. Your copy has it on the first target, at {}.", number + 1,
                         placeName(asked), placeName(target));
                }
            }

            return objective;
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

        /// <summary><paramref name="numbers"/> with <paramref name="script"/>'s checks of the objectives that aren't read.</summary>
        static ScriptNumbers withLeftOut(ScriptNumbers numbers, const MissionScript& script)
        {
            const std::vector<ScriptCheck> checks = script.checks();

            for (size_t objective = 0; objective < numbers.objectives.size(); objective++)
            {
                const ScriptCheck* const check = numbers.objectives[objective].empty()
                                                     ? checkOf(script, checks, static_cast<int32_t>(objective))
                                                     : nullptr;

                if (check != nullptr)
                {
                    numbers.leftOut.insert(check->line);
                }
            }

            return numbers;
        }

        ScriptNumbers ownNumbers()
        {
            const auto building = [this](int32_t number)
            {
                const EditorObject* const meant = meantBy(number);
                return meant != nullptr ? _map.objectPartId(*meant) : number;
            };

            return {.building = building,
                    .place = [this](int32_t x, int32_t y) { return placeOnGround(x, y); },
                    .objectives = _objectives,
                    .primaries = _primaries};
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

        /// <summary>An objective of the mission's in a script's meaning, "1.2" for team 1's second.</summary>
        static std::string objectiveName(size_t team, size_t place)
        {
            return std::format("{}.{}", team + 1, place + 1);
        }

        /// <summary>The cell of a place, or the place itself when it isn't the one a save writes of its cell.</summary>
        std::string placeOnGround(int32_t x, int32_t y) const
        {
            if (const std::optional<MCMapCell> cell = groundAt(x, y); cell.has_value())
            {
                // What the 1998 editor and the port round otherwise.
                constexpr int32_t Rounded = 1;
                int32_t middleX = 0;
                int32_t middleY = 0;
                _map.cellToWorld(cell->Col, cell->Row, &middleX, &middleY);

                if (std::abs(middleX - x) <= Rounded && std::abs(middleY - y) <= Rounded)
                {
                    return std::format("{},{}", cell->Col, cell->Row);
                }
            }

            return std::format("{} {}", x, y);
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

        /// <summary>
        /// Whether the mission read has the side of <paramref name="object"/>: its own, or that of what controls it.
        /// </summary>
        bool hasSide(const EditorObject& object) const
        {
            const auto isIt = [&object](const FoundBuilding& building)
            { return std::ranges::contains(building.controlled, &object); };
            const MCMapCell at{.Col = object.cellCol, .Row = object.cellRow};
            const auto& buildings = _result.Mission.Buildings;
            const auto own = std::ranges::find(buildings, at, &MCMissionBuilding::At);
            return object.side == MCMapSide::Neutral || (own != buildings.end() && own->Side.has_value()) ||
                   std::ranges::any_of(_buildings, isIt);
        }

        /// <summary>
        /// Says which controls lost what they control: one is known by its cell, and another building may have that.
        /// </summary>
        void noteLostLinks()
        {
            for (const FoundBuilding& control : _buildings)
            {
                const MCMapCell at{.Col = control.object->cellCol, .Row = control.object->cellRow};
                const auto isIt = [&](const MCMissionBuilding& building)
                { return building.At == at && building.Controls.size() == control.controlled.size(); };

                if (!control.controlled.empty() && !std::ranges::any_of(_result.Mission.Buildings, isIt))
                {
                    const EditorObject* const over = _map.objectCoveringCell(at.Col, at.Row);
                    note("The {} at {} controls {}. Your copy will not have all of them: {}.",
                         objectTypeName(control.object->id), placeName(at),
                         counted(control.controlled.size(), "building", "buildings"),
                         over != nullptr && over != control.object
                             ? std::format("it stands under a {}", objectTypeName(over->id))
                             : std::string("some of them stand under another"));
                }
            }
        }

        /// <summary>
        /// Says which controls, bays and turrets of the ground the script says nothing of: a save writes every one's part.
        /// </summary>
        void noteUnnamed()
        {
            std::set<const EditorObject*> known;
            std::string first;
            size_t count = 0;

            for (const FoundBuilding& building : _buildings)
            {
                known.insert(building.object);
                known.insert(building.controlled.begin(), building.controlled.end());
            }

            for (const EditorObject* object : _map.objects)
            {
                if (!isMissionStructure(objectIdClass(object->id)) || known.contains(object))
                {
                    continue;
                }

                _unnamed.insert(_map.objectPartId(*object));

                if (count++ == 0)
                {
                    first = std::format("a {} at {}", objectTypeName(object->id), placeName(*object));
                }
            }

            if (count > 0)
            {
                note("The script does not use {} on the map, the first {}. Your copy adds each to the script.",
                     counted(count, "building", "buildings"), first);
            }
        }

        /// <summary>Says what of the mission put on the map its text doesn't have.</summary>
        void checkKept()
        {
            std::map<int32_t, std::vector<const EditorObject*>> sidesLost;

            for (const FoundBuilding& building : _buildings)
            {
                if (!hasSide(*building.object))
                {
                    sidesLost[building.object->side].push_back(building.object);
                }
            }

            for (const auto& [side, objects] : sidesLost)
            {
                if (objects.size() > PIECES_NAMED)
                {
                    note("{} buildings belong to {}. In your copy they are neutral. The first is the {} at {}.",
                         objects.size(), sideInSentence(side), objectTypeName(objects.front()->id),
                         placeName(*objects.front()));
                    continue;
                }

                for (const EditorObject* const object : objects)
                {
                    note("The {} at {} belongs to {}. In your copy it is neutral.", objectTypeName(object->id),
                         placeName(*object), sideInSentence(side));
                }
            }

            noteLostLinks();
            noteUnnamed();

            for (size_t team = 0; team < TEAMS; team++)
            {
                const size_t kept = _result.Mission.Objectives[team].size();

                if (kept < _put[team])
                {
                    note("{} has {} objectives. Your copy keeps the first {}.", sideName(TEAM_WORDS[team].side),
                         _put[team], kept);
                }
            }
        }

        /// <summary>How a line ends that sets a flag.</summary>
        static constexpr std::string_view FLAG_SET = "=true";
        /// <summary>How a script asks whether the time is up, and the check an objective fails by then.</summary>
        static constexpr std::string_view TIME_IS_UP = "gettimeleft==0.0";
        static constexpr std::string_view TIME_OUT = "if(gettimeleft==0.0)then";
        /// <summary>How it asks whether the building it named last is destroyed.</summary>
        static constexpr std::string_view IS_DEAD = "if(isdead(x))then";
        /// <summary>How the names of the game's profiles start.</summary>
        static constexpr size_t PROFILE_PREFIX_SIZE = 2;
        static constexpr std::string_view MECH_PREFIX = "pm";
        static constexpr std::string_view VEHICLE_PREFIX = "pv";
        /// <summary>The room file's packet with the map's description.</summary>
        static constexpr size_t DESCRIPTION_PACKET = 1;

        MultiMap& _map;
        DaoDatabase& _database;
        const FinishedMap& _finished;
        const GameFileReader& _read;
        /// <summary>The mission's file: its text, which the caller has, and its values.</summary>
        std::string_view _fitText;
        FitText _fit;
        /// <summary>The file of the units' orders.</summary>
        FitText _orders{{}};
        /// <summary>The game's units and parts, once a unit has equipment of its own.</summary>
        std::optional<MissionStock> _stock;
        /// <summary>The units of the mission's own profiles, by their names in lower case; none for one that doesn't read.</summary>
        std::map<std::string, std::optional<UnitOfProfile>> _equipped;
        MissionScript _script;
        MissionReadBack _result;
        /// <summary>The buildings, in the script's order, and the place in it of each it names.</summary>
        std::vector<FoundBuilding> _buildings;
        std::map<std::string, size_t> _names;
        std::map<const EditorObject*, size_t> _places;
        /// <summary>Whether the script counts a tile's buildings by their cells (findNumbersByCell).</summary>
        bool _isByCell = false;
        /// <summary>The names of those not on the ground.</summary>
        std::set<std::string> _gone;
        /// <summary>The objectives' markers, by their numbers; those that go on an objective are taken out.</summary>
        std::map<int32_t, MCMapCell> _markers;
        /// <summary>The objectives' actions that are done from the start, "obj_1_action_1_success": their markers.</summary>
        std::set<std::string> _doneAtStart;
        /// <summary>How many of each team's objectives are primary, and are on the map.</summary>
        std::array<int32_t, TEAMS> _primaries = {};
        std::array<size_t, TEAMS> _put = {};
        /// <summary>By the script's number for it, each objective as it is in the mission, "1.2"; empty for one left out.</summary>
        std::vector<std::string> _objectives;
        /// <summary>The buildings on the ground the script says nothing of, by their numbers.</summary>
        std::set<int32_t> _unnamed;
        /// <summary>What lines of the scripts do that is in a note of its own, as their meaning says it, or what they set.</summary>
        std::set<std::pair<std::string, std::string>> _noted;
        /// <summary>Why the last objective wasn't read.</summary>
        std::string _notUnderstood;
        /// <summary>Each unit's group and place in it, and the time the script brings each in at, by its number.</summary>
        std::vector<MCUnitSlot> _slots;
        std::map<int32_t, int32_t> _entries;
        /// <summary>The brains that aren't the map editor's, and how many units have each.</summary>
        std::map<std::string, size_t> _ownBrains;
        size_t _unitsMoved = 0;
        /// <summary>A unit put beside its place in the map's files.</summary>
        struct PutBeside
        {
            std::string unit;
            std::string from;
            std::string to;
        };

        std::vector<PutBeside> _putBeside;
        size_t _notesLeftOut = 0;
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

    return MissionReader(static_cast<MultiMap&>(map), database, finished, read, *fit).run();
}
