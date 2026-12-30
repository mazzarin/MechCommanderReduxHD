#include "stdafx.h"
#include "MissionReader.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>

#include "DaoDatabase.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "PilotRecord.h"
#include "StaticObject.h"
#include "UnitBrain.h"
#include "mission/MCOrdersScript.h"
#include "platform/MCWindows1252.h"

namespace
{
    /// <summary>What a note on a solo mission's units that the map shows beside their places ends with.</summary>
    constexpr std::string_view STAYS = "In your copy, each unit keeps its place until you move it.";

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
}

std::string scriptOf(const FitText& fit, const std::string& mission)
{
    return fit.find("Script", "ScenarioScript").value_or(mission);
}

MissionReader::MissionReader(EditorMap& map, DaoDatabase& database, const FinishedMap& finished,
                             const GameFileReader& read, std::string_view fit)
    : _map(map)
    , _database(database)
    , _finished(finished)
    , _read(read)
    , _fitText(fit)
    , _fit(fit)
    , _script(read, scriptOf(_fit, finished.Mission))
{
}

void MissionReader::readFlags(MCMissionSource& mission) const
{
    for (const EditorObject* object : _map.objects)
    {
        if (isAreaFlag(object->id))
        {
            mission.Markers.push_back({.Col = object->cellCol, .Row = object->cellRow});
        }
    }
}

void MissionReader::readDropZones(MCMissionSource& mission, size_t teams)
{
    const auto mostZones = static_cast<int32_t>(teams * MCMissionLimit::DropZones);
    const int32_t count = _fit.whole(CAMPAIGN_BLOCK, "NumDropZones");
    ZonesLike like;

    for (int32_t zone = 0; zone < limited(count, 0, mostZones, "The number of drop zones"); zone++)
    {
        const std::string block = std::format("DropZone{}", zone);
        const std::optional<MCMapCell> cell = placeIn(block);

        if (!cell.has_value())
        {
            note("Drop zone {} is not on the map.", zone + 1);
            continue;
        }

        const MCDropZoneFormation formation = _map.isMatchMap()
                                                  ? MCDropZoneFormation{.Facing = facingIn(block, like.hasDirections),
                                                                        .Square = squareIn(block, like.hasPlaces)}
                                                  : soloZoneIn(block, *cell, like);
        mission.DropZones[static_cast<size_t>(zone) / MCMissionLimit::DropZones].push_back(
            {.At = *cell, .Formation = formation});
    }

    if (!like.hasPlaces)
    {
        note("The 'Mechs in the drop zones have special positions. Your copy has squares of the standard size.");
    }

    if (!like.hasDirections)
    {
        note("The 'Mechs in the drop zones have special directions. Your copy has the nearest standard ones.");
    }

    if (!like.areNear)
    {
        note("Some units start too far from their drop zones. Your copy puts them nearer.");
    }

    if (!like.areWhole)
    {
        note("The positions in the drop zones have decimals. Your copy has whole numbers.");
    }

    mission.MusicTrack =
        limited(_fit.whole(MUSIC_BLOCK, "scenarioTuneNum"), 0, MCMissionLimit::MusicTracks, "The music track");
}

std::string_view MissionReader::sideName(int32_t side) const
{
    if (!_map.isMatchMap())
    {
        return side == MCMapSide::Team2 ? "the enemy" : "the player";
    }

    return MCMissionWords::MatchSides[static_cast<size_t>(side)];
}

std::string MissionReader::sideInSentence(int32_t side) const
{
    return std::format("{}{}", side == MCMapSide::Third ? "the " : "", sideName(side));
}

std::string MissionReader::inQuotes(std::string_view text)
{
    const std::string shown = MCWindows1252::Utf8Of(std::string(text.substr(0, MOST_QUOTED)));
    return std::format("\"{}{}\"", shown, text.size() > MOST_QUOTED ? "..." : "");
}

std::string MissionReader::counted(size_t count, std::string_view one, std::string_view many)
{
    return std::format("{} {}", count, count == 1 ? one : many);
}

std::string MissionReader::cut(std::string text, size_t most, std::string_view what)
{
    if (text.size() > most)
    {
        note("{} has {} letters. Your copy keeps the first {}.", what, text.size(), most);
        text.resize(most);
    }

    return text;
}

void MissionReader::cut(CString& text, size_t most, std::string_view what)
{
    text = cut(std::string(text.GetString()), most, what).c_str();
}

void MissionReader::noteUnreadFiles()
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

int32_t MissionReader::limited(int32_t value, int32_t least, int32_t most, std::string_view what)
{
    const int32_t kept = (std::clamp)(value, least, most);

    if (kept != value)
    {
        note("{} is {}. The editor allows {} to {}, so your copy has {}.", what, value, least, most, kept);
    }

    return kept;
}

int32_t MissionReader::timeKept(int32_t seconds, int32_t leastMinutes, std::string_view what)
{
    const int32_t kept =
        limited(seconds, leastMinutes * SECONDS_A_MINUTE, MCMissionLimit::TimeLimitMinutes * SECONDS_A_MINUTE,
                std::format("{}, in seconds,", what));
    const int32_t over = kept > MCUnitEntry::Latest ? kept % SECONDS_A_MINUTE : 0;

    if (over > 0)
    {
        note("{} is {} seconds. After {}, the editor uses whole minutes, so your copy has {} minutes.", what, kept,
             MCUnitEntryTimeText(MCUnitEntry::Latest), kept / SECONDS_A_MINUTE);
    }

    return kept - over;
}

void MissionReader::readEnvironment(MCMissionSource& mission)
{
    const std::string time = lowerOf(_fit.find(ENVIRONMENT_BLOCK, "TimeOfDay").value_or(std::string()));
    const auto word = std::ranges::find(MCMissionWords::TimesOfDay, std::string_view(time));

    if (word != MCMissionWords::TimesOfDay.end())
    {
        mission.TimeOfDay = static_cast<int32_t>(word - MCMissionWords::TimesOfDay.begin());
    }

    const std::string sky = lowerOf(_fit.find(ENVIRONMENT_BLOCK, "Weather").value_or(std::string()));
    const auto weather =
        std::ranges::find_if(MISSION_WEATHERS, [&sky](const MissionWeather& one) { return lowerOf(one.name) == sky; });

    if (weather != MISSION_WEATHERS.end())
    {
        mission.Weather = static_cast<int32_t>(weather->value);
    }
}

MCMapCell MissionReader::cellAt(int32_t x, int32_t y) const
{
    MCMapCell cell;
    _map.worldToCell(x, y, &cell.Col, &cell.Row);
    return cell;
}

std::optional<MCMapCell> MissionReader::groundAt(double x, double y) const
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

std::optional<MCMapCell> MissionReader::placeIn(const std::string& block) const
{
    const std::optional<double> x = _fit.number(block, "PositionX");
    const std::optional<double> y = _fit.number(block, "PositionY");
    return x.has_value() && y.has_value() ? groundAt(*x, *y) : std::nullopt;
}

double MissionReader::numberIn(const std::string& block, std::string_view key, size_t unit, double start)
{
    return _fit.number(block, std::format("{}{}", key, unit)).value_or(start);
}

std::optional<double> MissionReader::spacingOf(const std::string& block, size_t way)
{
    // A place is in whole units of the world.
    constexpr double Near = 1.0;
    const MCDropZone::Square& square = MCDropZone::Squares[way];
    std::array<std::pair<double, double>, MCDropZone::Others> places;

    for (size_t i = 0; i < places.size(); i++)
    {
        places[i] = {numberIn(block, "OffsetX", i + 1, square[i].X), numberIn(block, "OffsetY", i + 1, square[i].Y)};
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

int32_t MissionReader::squareIn(const std::string& block, bool& isExact)
{
    constexpr int32_t Units = static_cast<int32_t>(MCDropZone::Others) + 1;
    const bool isWhole = _fit.whole(block, "NumSlots", Units) == Units && numberIn(block, "OffsetX", 0, 0.0) == 0.0 &&
                         numberIn(block, "OffsetY", 0, 0.0) == 0.0;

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

MCDropZoneFormation MissionReader::soloZoneIn(const std::string& block, const MCMapCell& cell, ZonesLike& like)
{
    bool isSquare = true;
    MCDropZoneFormation formation{.Facing = facingIn(block, like.hasDirections), .Square = squareIn(block, isSquare)};
    formation.Units = limited(_fit.whole(block, "NumSlots", MCDropZone::Units), 1, MCDropZone::Units,
                              "The number of units at a drop zone");
    MCScriptPlace middle;
    _map.cellToWorld(cell.Col, cell.Row, &middle.X, &middle.Y);
    // How far a place is from another, as far as the text of a mission takes it.
    const auto away = [&like](double place, double from, int32_t most)
    {
        const double taken = (std::clamp)(place, from - most, from + most);
        like.areNear = like.areNear && taken == place;
        like.areWhole = like.areWhole && place == std::trunc(place);
        return static_cast<int32_t>(std::lround(taken) - std::lround(from));
    };

    const double zoneX = _fit.number(block, "PositionX").value_or(middle.X);
    const double zoneY = _fit.number(block, "PositionY").value_or(middle.Y);
    constexpr int32_t Shift = MCMissionLimit::Shift;
    formation.First = {.X = away(zoneX + numberIn(block, "OffsetX", 0, 0.0), middle.X, Shift),
                       .Y = away(zoneY + numberIn(block, "OffsetY", 0, 0.0), middle.Y, Shift)};
    const double firstX = middle.X + formation.First.X;
    const double firstY = middle.Y + formation.First.Y;
    // The file has no places for the units that the zone doesn't take.
    const MCDropZone::Square& square = MCDropZone::Squares[static_cast<size_t>(formation.Square)];
    MCDropZone::Square places = square;

    for (size_t i = 0; i < places.size(); i++)
    {
        const std::optional<double> x = _fit.number(block, std::format("OffsetX{}", i + 1));
        const std::optional<double> y = _fit.number(block, std::format("OffsetY{}", i + 1));

        if (x.has_value() && y.has_value())
        {
            places[i] = {.X = away(zoneX + *x, firstX, MCMissionLimit::FromFirst),
                         .Y = away(zoneY + *y, firstY, MCMissionLimit::FromFirst)};
        }
    }

    formation.Rest = places == square ? std::nullopt : std::optional(places);
    return formation;
}

int32_t MissionReader::facingIn(const std::string& block, bool& isExact)
{
    const double first = numberIn(block, "Rotation", 0, 0.0);
    const auto ways = static_cast<int32_t>(MCMissionWords::Ways.size());
    const auto nearest =
        static_cast<int32_t>(std::lround(std::remainder(first, MCDropZone::WholeTurn) / MCDropZone::DegreesAWay));
    const int32_t facing = (nearest + ways) % ways;

    for (size_t unit = 0; unit <= MCDropZone::Others; unit++)
    {
        const double apart = numberIn(block, "Rotation", unit, first) - MCDropZone::DegreesOf(facing);
        isExact = isExact && std::remainder(apart, MCDropZone::WholeTurn) == 0.0;
    }

    return facing;
}

void MissionReader::readBriefing(MissionText& text, std::string_view key, std::string_view whose)
{
    const std::string name = _fit.find(CAMPAIGN_BLOCK, key).value_or(std::string());
    const std::optional<std::string> file = gameTextOf(_read, MISSIONS_FOLDER, name, {});
    text = MissionText();

    if (!file.has_value())
    {
        note("{}'s briefing file {} is missing.", whose, inQuotes(name));
        return;
    }

    if (isEditorsBriefing(*file))
    {
        TextInMemory lines(*file);
        text.read(lines);
    }
    else if (!readPlainBriefing(text, plainText(*file)))
    {
        note("{}'s briefing {} has a different layout. The editor put all the text after the title in the "
             "dispatch.",
             whose, inQuotes(name));
    }

    const std::string what = std::format("{}'s briefing", whose);
    cut(text.title, MCMissionLimit::Title, what + "'s title");
    cut(text.dispatch, MCMissionLimit::Briefing, what);
    cut(text.fireSupport, MCMissionLimit::Briefing, what + "'s fire support");
    cut(text.tacticalNotice, MCMissionLimit::Briefing, what + "'s tactical warning");
    cut(text.closing, MCMissionLimit::Briefing, what + "'s tactical notice");
}

bool MissionReader::isEditorsBriefing(const std::string& text)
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
        lines[1] != "%fs" + std::string(Rule) || !lines[2].starts_with(TitleStart) || !lines[2].ends_with(TitleEnd))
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
        const size_t next = std::ranges::find_if(lines.begin() + static_cast<ptrdiff_t>(at), lines.end(),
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

bool MissionReader::readPlainBriefing(MissionText& text, const std::string& plain)
{
    constexpr std::string_view Head = "****CLASSIFIED****";
    constexpr std::string_view End = "<<<<END DISPATCH";
    constexpr std::string_view Title = "***";
    constexpr std::string_view Break = "\r\n";
    constexpr std::string_view Support = "FIRE SUPPORT:";
    // What a save writes of the settings, under it.
    constexpr std::array<std::string_view, 3> SupportLines = {"ARTILLERY:", "SENSOR PROBE:", "CAMERA DRONE:"};
    constexpr std::string_view Warning = "**TACTICAL WARNING**";
    constexpr std::string_view Notice = "**TACTICAL NOTICE**";
    constexpr char Item = '*';
    std::string objectives;
    std::string description;
    std::string warnings;
    std::string notices;
    std::string* part = &objectives;
    bool hasSupport = false;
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

        if (text.title.IsEmpty() && said.size() > 2 * Title.size() && said.starts_with(Title) && said.ends_with(Title))
        {
            text.title = std::string(trimmed(said.substr(Title.size(), said.size() - 2 * Title.size()))).c_str();
            continue;
        }

        if (said == Support || said == Warning || said == Notice)
        {
            hasSupport = hasSupport || said == Support;
            part = said == Support ? &description : said == Warning ? &warnings : &notices;
            continue;
        }

        if (hasSupport &&
            std::ranges::any_of(SupportLines, [said](std::string_view start) { return said.starts_with(start); }))
        {
            continue;
        }

        // Under these each line of an item is one of the file's. A save puts the first item's mark there.
        if (part == &warnings || part == &notices)
        {
            if (said.starts_with(Item) && part->empty())
            {
                said.remove_prefix(1);
            }
            else if (!said.starts_with(Item) && !said.empty() && part->ends_with(Break) && !part->ends_with("\n\r\n"))
            {
                part->replace(part->size() - Break.size(), Break.size(), " ");
            }
        }

        part->append(said).append(Break);
    }

    text.dispatch = std::string(trimmed(objectives)).c_str();
    text.fireSupport = std::string(trimmed(description)).c_str();
    text.tacticalNotice = std::string(trimmed(warnings)).c_str();
    text.closing = std::string(trimmed(notices)).c_str();
    return hasSupport;
}

std::string MissionReader::plainText(std::string_view text)
{
    std::string plain;

    for (size_t at = 0; at < text.size(); at++)
    {
        if (text[at] != '%' || at + 1 >= text.size())
        {
            plain += text[at] == '\n' ? "" : std::string(1, text[at]);
            continue;
        }

        constexpr size_t FontCode = 2;
        constexpr size_t ColorCode = 3;

        switch (text[++at])
        {
            case 'n':
                plain += "\r\n";
                break;
            case 't':
            {
                while (at + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[at + 1])) != 0)
                {
                    at++;
                }

                break;
            }
            case 'c':
                break;
            case 'f':
                at += text.substr(at).starts_with("fc") ? ColorCode - 1 : FontCode - 1;
                break;
            default:
                // No code of the game's: "by 50% %n".
                plain.append(1, '%').append(1, text[at]);
                break;
        }
    }

    return plain;
}

void MissionReader::readUnits()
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
        const auto part = static_cast<int32_t>(unit) + 1;
        units.push_back(isOnMap(part) ? readUnit(part) : nullptr);
    }

    readAllOrders(units);
    notePutBeside();
    noteShownAsOthers();

    if (_unitsMoved > 0)
    {
        const std::string units = counted(_unitsMoved, "unit", "units");

        if (_map.isMatchMap())
        {
            note("The editor moved {} to the nearest cell and direction.", units);
        }
        else
        {
            note("The map shows {} at the nearest cell and direction. {}", units, STAYS);
        }
    }

    if (_unitsWithDecimals > 0 && !_map.isMatchMap())
    {
        note("The position or direction of {} has decimals. Your copy has whole numbers.",
             counted(_unitsWithDecimals, "unit", "units"));
    }
}

void MissionReader::noteShownAsOthers()
{
    if (!_shownAsOthers.empty())
    {
        note("The editor does not offer the type of {}. Your copy keeps each as it is. The map shows another type "
             "in its place: for {}, the {}.",
             counted(_shownAsOthers.size(), "unit", "units"), _shownAsOthers.front().unit, _shownAsOthers.front().type);
    }
}

void MissionReader::notePutBeside()
{
    const bool isMatch = _map.isMatchMap();
    const std::string stays = isMatch ? std::string() : std::format(" {}", STAYS);

    if (_putBeside.size() > PIECES_NAMED)
    {
        const auto& [unit, from, to] = _putBeside.front();
        note("{} units had no free place. The {} each {} a near one. The first is {}, from {} to {}.{}",
             _putBeside.size(), isMatch ? "editor moved" : "map shows", isMatch ? "to" : "at", unit, from, to, stays);
        return;
    }

    for (const auto& [unit, from, to] : _putBeside)
    {
        note("{} had no free place at {}. The {} it {} {}.{}", unit, from, isMatch ? "editor moved" : "map shows",
             isMatch ? "to" : "at", to, stays);
    }
}

void MissionReader::readAllOrders(const std::vector<MoverObject*>& units)
{
    const std::string file = _fit.find(WARRIORS_BLOCK, "BrainParameterFile").value_or(_finished.Mission);
    const std::optional<std::string> text = gameTextOf(_read, WARRIORS_FOLDER, file, FIT_EXTENSION);

    // A campaign's units have none: each has a script of its own.
    if (!text.has_value() && _map.isMatchMap())
    {
        note("The file with the units' orders, {}, is missing. The units have no orders here.", inQuotes(file));
        return;
    }

    _ordersFile = text.has_value() ? file : std::string();
    _orders = FitText(text.value_or(std::string()));
    const std::map<int32_t, std::string> ordersOf = ordersByUnit(text.value_or(std::string()));

    for (size_t unit = 0; unit < units.size(); unit++)
    {
        if (units[unit] != nullptr)
        {
            const int32_t part = unitInPlaceOf(static_cast<int32_t>(unit) + 1);
            const int32_t warrior = _fit.whole(std::format("Part{}", part), "Pilot", part);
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
                 "so they have no orders here. If you save the mission by the same name, the script stays as {}{}{}.",
                 counted(given, "unit", "units"), inQuotes(brain), brain, SCRIPT_EXTENSION, KEPT_ORDERS_SUFFIX);
            _map.unreadOrdersScripts.insert(lowerOf(brain));
            continue;
        }

        note("The orders of {} are in a hand-written script, {}. The editor cannot read it, so they have no "
             "orders here.",
             counted(given, "unit", "units"), inQuotes(brain));
    }
}

std::map<int32_t, std::string> MissionReader::ordersByUnit(const std::string& text)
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

void MissionReader::readGroups(size_t units)
{
    _slots.assign(units, {.Side = MCMapSide::Team1, .Group = -1, .Role = 0});

    const bool isMatch = _map.isMatchMap();
    const std::array<int32_t, 3> sides = isMatch ? std::array{MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third}
                                                 : std::array{MCMapSide::Player, MCMapSide::Team1, MCMapSide::Team2};

    for (const int32_t side : sides)
    {
        for (int32_t group = 0; group < MCUnitGroups; group++)
        {
            const std::string block = std::format("Commander{}Group:{}", MCMissionUnitCommander(side, isMatch), group);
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

void MissionReader::readEntries()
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

MoverObject* MissionReader::readUnit(int32_t part)
{
    const std::string block = std::format("Part{}", part);
    const int32_t own = unitInPlaceOf(part);
    const std::string ownBlock = std::format("Part{}", own);
    const std::string profile = _fit.find(ownBlock, "ObjectProfile").value_or(std::string());
    const std::optional<UnitOfProfile> equipped = equippedUnitOf(profile);
    const std::optional<MCMapCell> cell = placeIn(block);

    if (!cell.has_value())
    {
        note("Unit {} ({}) is not on the map.", part, inQuotes(profile));
        return nullptr;
    }

    std::unique_ptr<MoverObject> unit = unitOf(equipped.has_value() ? equipped->stock : profile, *cell, block);

    if (const std::optional<std::string> shown = unit == nullptr ? shownAs(profile) : std::nullopt; shown.has_value())
    {
        // Some have none like them: 1998's Towed Turret.
        constexpr std::string_view AnyMech = "PM101100";
        constexpr std::string_view AnyVehicle = "PV20500";
        unit = unitOf(*shown, *cell, block);

        if (unit == nullptr)
        {
            unit = unitOf(std::string(shown->starts_with(MECH_PREFIX) ? AnyMech : AnyVehicle), *cell, block);
        }

        // An Elemental's is another name for the editor's own.
        if (unit != nullptr && !vehicleOfFile(_database, profile).has_value())
        {
            unit->unitFile = profile;
            _shownAsOthers.push_back(
                {.unit = std::format("unit {} ({})", part, inQuotes(profile)), .type = unitTypeNameOf(*unit)});
        }
    }

    if (unit == nullptr)
    {
        note("Unit {} has a type that the editor does not have, {}.", part, inQuotes(profile));
        return nullptr;
    }

    const ObjectType& type = objectLibrary->moverGroups[objectIdGroup(unit->id)].types[objectIdType(unit->id)];

    // Of one kind's body and another's file: 1998's editor had such.
    if (const int32_t body = _fit.whole(ownBlock, "ObjectNumber");
        body > 0 && body <= MCMissionLimit::GameType && body != gameTypeNumber(_database, type))
    {
        unit->body = body;
    }

    // Another's escort knows it by them.
    const MCUnitSlot& slot = _slots[static_cast<size_t>(part) - 1];
    unit->forceGroup = slot.Group;
    unit->role = slot.Role;

    readPilot(*unit, _fit.whole(ownBlock, "Pilot", own));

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

    readMore(*unit, part);

    if (!_map.addMoverNear(*unit))
    {
        note("Unit {} ({}) has no free place near {}. The editor left it out.", part, inQuotes(profile),
             placeName(*cell));
        return nullptr;
    }

    if (!_map.isMatchMap())
    {
        unit->setShift(_map.shiftOf(*unit, _fit.whole(block, "PositionX"), _fit.whole(block, "PositionY"),
                                    _fit.whole(block, "Rotation")));
    }

    if (unit->cellCol != cell->Col || unit->cellRow != cell->Row)
    {
        _putBeside.push_back({.unit = std::format("unit {} ({})", part, inQuotes(profile)),
                              .from = placeName(*cell),
                              .to = placeName(*unit)});
    }

    return unit.release();
}

std::optional<UnitOfProfile> MissionReader::equippedUnitOf(const std::string& profile)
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

std::optional<std::string> MissionReader::shownAs(const std::string& profile)
{
    // 1998's special ones are numbered after the one they were made of: 207350 and 207360 after 207300.
    constexpr int32_t Specials = 100;

    if (const std::optional<int32_t> vehicle = vehicleOfFile(_database, profile); vehicle.has_value())
    {
        return std::format("{}{}", VEHICLE_PREFIX, *vehicle);
    }

    const std::optional<std::string>& file = profileText(profile);

    if (!file.has_value())
    {
        return std::nullopt;
    }

    const FitText settings(*file);
    const int32_t number = settings.whole("General", "ID");
    return std::format("{}{}", settings.find("Header", "FileType") == "MechProfile" ? MECH_PREFIX : VEHICLE_PREFIX,
                       number - number % Specials);
}

std::optional<UnitOfProfile> MissionReader::readEquippedUnit(const std::string& profile)
{
    const std::optional<std::string>& file = profileText(profile);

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

const std::optional<std::string>& MissionReader::profileText(const std::string& profile)
{
    const auto [known, isNew] = _profileTexts.try_emplace(lowerOf(profile));

    if (isNew)
    {
        known->second = gameTextOf(_read, PROFILES_FOLDER, profile, FIT_EXTENSION);
    }

    return known->second;
}

bool MissionReader::isGameProfile(std::string_view profile)
{
    const std::string kind = lowerOf(profile.substr(0, PROFILE_PREFIX_SIZE));
    return kind == MECH_PREFIX || kind == VEHICLE_PREFIX;
}

std::unique_ptr<MoverObject> MissionReader::unitOf(const std::string& profile, const MCMapCell& cell,
                                                   const std::string& block)
{
    constexpr size_t PrefixSize = PROFILE_PREFIX_SIZE;
    constexpr size_t VariantDigit = 3;
    constexpr std::string_view VariantDigits = "143";
    const std::optional<int32_t> type =
        profile.size() > PrefixSize ? wholeNumberOf(std::string_view(profile).substr(PrefixSize)) : std::nullopt;

    if (!type.has_value() || *type <= 0 || !isGameProfile(profile))
    {
        return nullptr;
    }

    const int32_t rotation = _fit.whole(block, "Rotation");
    const int32_t facing = MoverObject::facingOf(rotation);
    const uint32_t frame = objectLibrary->findMoverFrame(*type, facing);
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

    if ((rotation - facing) % MoverObject::WHOLE_TURN != 0 || _fit.whole(block, "PositionX") != x ||
        _fit.whole(block, "PositionY") != y)
    {
        _unitsMoved++;
    }

    // The game takes parts of a unit of the world and of a degree; no mission of 1998's has any.
    const auto hasDecimals = [this, &block](std::string_view key)
    {
        const double value = _fit.number(block, key).value_or(0.0);
        return value != std::trunc(value);
    };

    if (std::ranges::any_of(std::array<std::string_view, 3>{"PositionX", "PositionY", "Rotation"}, hasDecimals))
    {
        _unitsWithDecimals++;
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

int32_t MissionReader::sideOfTeam(int32_t team) const
{
    // Of a solo mission's three, the player's and its allies' are one side to the editor.
    if (!_map.isMatchMap())
    {
        return team == MCMatchUnitTeam(MCMapSide::Team2) ? MCMapSide::Team2 : MCMapSide::Team1;
    }

    for (const int32_t side : {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third})
    {
        if (MCMatchUnitTeam(side) == team)
        {
            return side;
        }
    }

    return MCMapSide::Third;
}

bool MissionReader::hasSameSkills(const std::string& profile, const std::string& other) const
{
    constexpr std::array<std::pair<std::string_view, std::string_view>, 8> Skills = {{
        {"PersonalityTraits", "Professionalism"},
        {"PersonalityTraits", "Decorum"},
        {"PersonalityTraits", "Aggressiveness"},
        {"PersonalityTraits", "Courage"},
        {"Skills", "Piloting"},
        {"Skills", "Jumping"},
        {"Skills", "Sensors"},
        {"Skills", "Gunnery"},
    }};
    const FitText one(gameTextOf(_read, WARRIORS_FOLDER, profile, FIT_EXTENSION).value_or(std::string()));
    const FitText two(gameTextOf(_read, WARRIORS_FOLDER, other, FIT_EXTENSION).value_or(std::string()));
    return lowerOf(profile) == lowerOf(other) ||
           std::ranges::all_of(
               Skills, [&one, &two](const auto& skill)
               { return one.whole(skill.first, skill.second) == two.whole(skill.first, skill.second); });
}

void MissionReader::readPilot(MoverObject& unit, int32_t warrior)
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
            // The editor offers no aces.
            unit.rank = (std::min)(unit.rank, static_cast<int32_t>(MCMissionWords::Pilots.size()) - 1);

            // The editor offers those it has in colors ("Clan Regular (R/W)"), the first of each rank's. Another is one of
            // 1998's by name, or an ace.
            if (std::ranges::any_of(PaintSchemeNames, [&pilots](const char* scheme)
                                    { return std::strstr(pilots.m_Name, scheme) != nullptr; }) &&
                hasSameSkills(profile, std::format("PMW{:05}", unit.findPilotId(_database))))
            {
                return;
            }
        }
    }
    catch (DaoException* e)
    {
        e->Delete();
    }

    if (isFileName(profile) && gameTextOf(_read, WARRIORS_FOLDER, profile, FIT_EXTENSION).has_value())
    {
        unit.pilotFile = profile;
        return;
    }

    note("The editor does not have the pilot {}.", inQuotes(profile));
}

int32_t MissionReader::entryOf(int32_t part) const
{
    const int32_t id = MCUnitPartIds(_slots, _map.isMatchMap())[static_cast<size_t>(part) - 1];
    const auto entry = _entries.find(id);
    const bool isTimed = entry != _entries.end() && entry->second > 0 && entry->second <= MCUnitEntry::Latest;
    return isTimed ? entry->second : MCUnitEntry::OutOfPlay;
}

void MissionReader::readOrders(MoverObject& unit, const std::string& text, int32_t warrior)
{
    const std::string brain = _fit.find(std::format("Warrior{}", warrior), "Brain").value_or(std::string());
    std::istringstream orders(text);
    std::unique_ptr<UnitBrain> read(readBrain(brain.c_str(), orders, _map, warrior));

    // It runs its own as the mission has it. Not one that a save wrote: that knows a unit by its number, which the next save
    // may give another, and goes with the mission it was written for.
    const std::optional<std::string> own = read == nullptr && !_map.isMatchMap() && isUnitScriptName(brain)
                                               ? gameTextOf(_read, WARRIORS_FOLDER, brain, SCRIPT_EXTENSION)
                                               : std::nullopt;

    if (own.has_value() && !own->starts_with(MCOrdersScriptMark))
    {
        unit.script = brain;

        // A save writes the unit's own number for one, and nothing else (WriteScriptedWarrior). What the script's own start
        // sets again (the orders' library does in defaultBrain, which ubinit.abi calls) never mattered.
        const FitText values(text);
        const std::string block = std::format("Warrior{}", warrior);
        const std::string variable = block + "Static0";
        constexpr int32_t WholeNumber = 0;
        const int32_t variables = values.whole(block, "NumStaticVars");
        const bool isItsNumber =
            variables == 1 && values.whole(variable, "Type", -1) == WholeNumber &&
            lowerOf(values.find(variable, "Name").value_or(std::string())) == lowerOf(MCOrdersScriptUnit) &&
            values.whole(variable, "Value") == warrior;
        const std::string script = lowerOf(withoutComments(*own));
        const bool setsCells = script.contains("ubinit.abi") || script.contains("defaultbrain");
        // Its library sets those before this one, and leaves the others to the map maker's scripts.
        constexpr int32_t FirstSpareCell = 40;
        // How many a unit has (MCMechWarrior::NumMemoryCells).
        constexpr int32_t MostCells = 50;
        const auto isLost = [&](int32_t cell)
        { return !setsCells || values.whole(std::format("{}Cell{}", block, cell), "Cell") >= FirstSpareCell; };
        const auto cells = std::views::iota(0, std::clamp(values.whole(block, "NumCells"), 0, MostCells));

        if (std::ranges::any_of(cells, isLost) || (variables > 0 && !isItsNumber))
        {
            note("The script of unit {}, {}, starts with values from the file of the units' orders. Your copy does not "
                 "have them: put them in the script.",
                 warrior, inQuotes(brain));
            _result.IsScriptLost = true;
        }

        return;
    }

    if (read == nullptr)
    {
        if (std::ranges::any_of(BRAIN_NAMES, [&brain](const char* name) { return lowerOf(name) == lowerOf(brain); }))
        {
            note("The editor cannot read unit {}'s orders, {}. The unit has no orders here.", warrior, inQuotes(brain));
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

void MissionReader::findGuarded(GuardBrain& guard, int32_t warrior)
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
    else if (number > MCFirstStructurePartId)
    {
        note("The building that unit {} guards, number {}, is not on the map. The unit guards none here.", warrior,
             number);
    }
}

void MissionReader::noteSidesLost()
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
            note("{} buildings belong to {}. In your copy they are neutral. The first is the {} at {}.", objects.size(),
                 sideInSentence(side), objectTypeName(objects.front()->id), placeName(*objects.front()));
            continue;
        }

        for (const EditorObject* const object : objects)
        {
            note("The {} at {} belongs to {}. In your copy it is neutral.", objectTypeName(object->id),
                 placeName(*object), sideInSentence(side));
        }
    }
}

void MissionReader::checkKept()
{
    // A solo mission's own part gives them their sides (ScriptCarry.h).
    if (_map.isMatchMap())
    {
        noteSidesLost();
        noteUnnamed();
    }

    noteLostLinks();

    for (size_t team = 0; team < TEAMS; team++)
    {
        const size_t kept = _result.Mission.Objectives[team].size();

        if (kept < _put[team])
        {
            note("{} has {} objectives. Your copy keeps the first {}.", sideName(TEAM_WORDS[team].side), _put[team],
                 kept);
        }
    }
}
