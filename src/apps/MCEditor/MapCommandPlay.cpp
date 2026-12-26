#include "stdafx.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorPath.h"
#include "EditorTile.h"
#include "MapCommandParts.h"
#include "MapPack.h"
#include "MapOverlay.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "TileLibrary.h"
#include "main/MCTrialReport.h"
#include "mission/MCEventSentence.h"
#include "mission/MCMissionEventFields.h"
#include "network/MCMapUnits.h"
#include "platform/MCGameCopy.h"

#include <chrono>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <thread>

// The map command's play: the game started on the map with no one at the controls (main/MCMapTrial.h), and its report
// told by the mission's own names.

namespace
{
    constexpr int32_t SECONDS_PER_MINUTE = 60;
    constexpr std::chrono::milliseconds TIME_BETWEEN_LOOKS{50};
    /// <summary>The most events, and units that stayed where they were, that the text names: --json has them all.</summary>
    constexpr size_t EVENTS_SHOWN = 200;
    constexpr size_t STILL_SHOWN = 12;
    /// <summary>A unit that ends up within this many cells' going of its start hasn't gone anywhere.</summary>
    constexpr int32_t CELLS_STILL = 2;
    /// <summary>The last lines of the game's log that go with a stop it didn't explain.</summary>
    constexpr size_t LOG_LINES = 5;
    /// <summary>The lowest result of a single-player mission that is won (MCMissionEnd's WonAbove).</summary>
    constexpr int32_t LOWEST_WON = 4;
    /// <summary>A match's results that a team won.</summary>
    constexpr int32_t TEAM_1_WON = 1;
    constexpr int32_t TEAM_2_WON = 2;

    std::filesystem::path& gameProgram()
    {
        static std::filesystem::path program;
        return program;
    }

    std::string utf8Of(const std::filesystem::path& path)
    {
        const std::u8string text = path.u8string();
        return {text.begin(), text.end()};
    }

    /// <summary>A folder of a trial's own, gone with everything in it once the trial is over.</summary>
    class TrialFolder
    {
    public:
        TrialFolder()
        {
            std::random_device random;
            _path =
                std::filesystem::temp_directory_path() / std::format("mc-map-play-{:08x}{:08x}", random(), random());
            std::filesystem::create_directories(_path);
        }

        ~TrialFolder()
        {
            // One that can't go is the system's temporary files' to clear.
            std::error_code error;
            std::filesystem::remove_all(_path, error);
        }

        TrialFolder(const TrialFolder&) = delete;
        TrialFolder& operator=(const TrialFolder&) = delete;

        const std::filesystem::path& path() const { return _path; }

    private:
        std::filesystem::path _path;
    };

    std::vector<std::string> linesOf(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        std::vector<std::string> lines;

        for (std::string line; std::getline(stream, line);)
        {
            lines.push_back(std::move(line));
        }

        return lines;
    }

    /// <summary>What a trial said, and the game's last words when it stopped without saying why.</summary>
    struct Trial
    {
        std::vector<MCTrialLine> lines;
        std::vector<std::string> log;
        /// <summary>Whether it was ended here, as it had taken too long.</summary>
        bool isStuck = false;
    };

    CommandResult<Trial> played(const CommandMap& open, const CommandOptions& options)
    {
        const TrialFolder folder;
        const std::filesystem::path report = folder.path() / "report.txt";
        const std::filesystem::path log = folder.path() / "game.log";
        const std::filesystem::path user = folder.path() / "user";
        std::filesystem::create_directories(user);
        const MCTrialAsked asked{.Name = open.name,
                                 .Solo = !open.map().isMatchMap(),
                                 .Seconds = options.minutes * SECONDS_PER_MINUTE,
                                 .Attack = options.attack,
                                 .GameFolder = utf8Of(filePath(EditorDataPath())),
                                 .UserFolder = utf8Of(user),
                                 .Report = utf8Of(report)};
        std::vector<std::string> words = asked.Words();
        words.emplace(words.begin(), MCTrialAsked::Option);
        const auto game = MCGameCopy::Start(gameProgram(), words, log);

        if (!game)
        {
            return std::unexpected(std::format("The map can't be played: {}.", game.error()));
        }

        const auto until = std::chrono::steady_clock::now() + asked.Longest();
        Trial trial;

        while ((*game)->Running() && !trial.isStuck)
        {
            std::this_thread::sleep_for(TIME_BETWEEN_LOOKS);
            trial.isStuck = std::chrono::steady_clock::now() > until;
        }

        (*game)->Stop();

        for (const std::string& line : linesOf(report))
        {
            if (std::optional<MCTrialLine> read = MCTrialLine::Read(line); read.has_value())
            {
                trial.lines.push_back(std::move(*read));
            }
        }

        trial.log = linesOf(log);
        trial.log.erase(trial.log.begin(),
                        trial.log.end() - static_cast<ptrdiff_t>((std::min)(trial.log.size(), LOG_LINES)));
        return trial;
    }

    std::string clockText(double seconds)
    {
        const auto whole = static_cast<int32_t>(seconds);
        return std::format("{:>4}:{:02}", whole / SECONDS_PER_MINUTE, whole % SECONDS_PER_MINUTE);
    }

    /// <summary>A trial's report told by the mission's names.</summary>
    class TrialTeller
    {
    public:
        TrialTeller(CommandMap& open, const CommandOptions& options)
            : _open(open), _map(open.map()), _minutes(options.minutes), _mission(missionOf(open.map()))
        {
            for (const EditorObject* object : _map.movers)
            {
                const auto& mover = static_cast<const MoverObject&>(*object);
                _pieces[_map.unitPartId(mover, mover.side)] = &mover;
            }

            for (const EditorObject* object : _map.objects)
            {
                int32_t block = 0;
                int32_t vertex = 0;
                int32_t number = 0;
                _map.structureIndex(*object, &block, &vertex, &number);
                _pieces[MCStructurePartId(block, vertex, number)] = object;
            }
        }

        CommandReport tell(const Trial& trial)
        {
            _report.json = {{"map", _open.name}, {"minutes", _minutes}, {"events", MCOrderedJson::array()}};
            std::ranges::for_each(trial.lines, [this](const MCTrialLine& line) { tellLine(line); });

            finish(trial);
            return std::move(_report);
        }

    private:
        /// <summary>What a line's unit or building is called: by its own name, its type and its side.</summary>
        std::string nameOf(const MCTrialLine& line, MCOrderedJson& json) const
        {
            const auto piece = _pieces.find(line.Part);
            const bool isKnown = piece != _pieces.end() && !line.IsPlayers;
            const std::string own = isKnown ? piece->second->name : std::string();
            std::string type = line.Name;

            if (isKnown && line.Name.empty())
            {
                type = typeName(piece->second->id);
            }
            else if (!isKnown && line.Name.empty() && line.Cell.has_value())
            {
                type = laidAt(*line.Cell);
            }

            if (!own.empty())
            {
                json["name"] = own;
            }

            json["type"] = type;

            if (line.IsPlayers)
            {
                json["player's"] = true;
                return "the player's " + type;
            }

            const bool hasSide = line.Side.has_value() && *line.Side != MCMapSide::Neutral;

            if (hasSide)
            {
                json["side"] = sideName(_map, *line.Side);
            }

            // A captured building's side is said with what happened to it.
            const std::string side = hasSide && line.Event != MCTrialEvent::Captured
                                         ? std::format("{}{}", own.empty() ? "" : ", ", sideName(_map, *line.Side))
                                         : std::string();
            return own.empty() ? std::format("{}{}", type, side.empty() ? "" : " (" + side + ")")
                               : std::format("\"{}\" ({}{})", own, type, side);
        }

        /// <summary>What's laid on the tile of a cell: a wall or a bridge, which isn't one of the map's things.</summary>
        std::string laidAt(const std::array<int32_t, 2>& cell) const
        {
            const auto [col, row] = cell;
            const int32_t kind = _map.isCellInGrid(col, row)
                                     ? laidOn(*_map.getTile(col / MAP_CELLS_PER_TILE, row / MAP_CELLS_PER_TILE))
                                     : OVERLAY_NONE;
            return kind == OVERLAY_NONE ? "building" : laidName(kind);
        }

        void tellStart(const MCTrialLine& line) { (line.State == MCTrialState::Waiting ? _waiting : _started)++; }

        bool isTree(const MCTrialLine& line) const
        {
            const auto piece = _pieces.find(line.Part);
            return piece != _pieces.end() && isSingleTree(*piece->second);
        }

        void tellLine(const MCTrialLine& line)
        {
            switch (line.Event)
            {
                case MCTrialEvent::Started:
                    _hasStarted = true;
                    break;
                case MCTrialEvent::Unit:
                    tellStart(line);
                    break;
                case MCTrialEvent::UnitAtEnd:
                    tellEnd(line);
                    break;
                case MCTrialEvent::Ended:
                    _endedAt = line.At;
                    break;
                case MCTrialEvent::Stopped:
                    _stopped = line.Why;
                    break;
                case MCTrialEvent::Objective:
                    tellObjective(line);
                    break;
                case MCTrialEvent::MissionEvent:
                    tellMissionEvent(line);
                    break;
                case MCTrialEvent::Result:
                    tellResult(line);
                    break;
                case MCTrialEvent::Note:
                    addEvent(line, line.Why, {{"note", line.Why}});
                    break;
                default:
                {
                    if (isTree(line))
                    {
                        _trees++;
                        break;
                    }

                    tellPiece(line);
                    break;
                }
            }
        }

        void addEvent(const MCTrialLine& line, const std::string& what, const MCOrderedJson& said)
        {
            MCOrderedJson json = {{"at", line.At}};
            json.update(said);
            _report.json["events"].push_back(std::move(json));

            if (++_events <= EVENTS_SHOWN)
            {
                _lines += std::format("{}  {}\n", clockText(line.At), what);
            }
        }

        /// <summary>What happened to a unit or a building.</summary>
        void tellPiece(const MCTrialLine& line)
        {
            static const std::map<MCTrialEvent, std::string_view> WORDS = {
                {MCTrialEvent::Arrived, "came in"},         {MCTrialEvent::Disabled, "was disabled"},
                {MCTrialEvent::Destroyed, "was destroyed"}, {MCTrialEvent::ShutDown, "shut down"},
                {MCTrialEvent::StartedUp, "started up"},    {MCTrialEvent::Withdrew, "withdrew"},
                {MCTrialEvent::Captured, "was captured"}};
            const std::string_view word = WORDS.at(line.Event);
            MCOrderedJson json = {{"what", word}};
            const std::string name = nameOf(line, json);
            std::string by;

            if (line.Event == MCTrialEvent::Captured && line.Side.has_value())
            {
                by = std::format(" by {}", sideName(_map, *line.Side));
            }

            std::string at;

            if (line.Cell.has_value())
            {
                json["cell"] = cellJson((*line.Cell)[0], (*line.Cell)[1]);
                at = std::format(" at {}", cellText((*line.Cell)[0], (*line.Cell)[1]));
            }

            addEvent(line, std::format("{} {}{}{}", name, word, by, at), json);
        }

        void tellObjective(const MCTrialLine& line)
        {
            MCOrderedJson json = {{"what", "objective"}, {"description", line.Name}, {"state", line.State}};
            std::string whose;

            if (_map.isMatchMap())
            {
                // The game numbers team 1's, then team 2's.
                const auto ofTeam1 = static_cast<int32_t>(_mission.Objectives[0].size());
                const std::string team = teamName(_map, line.Number.value_or(0) < ofTeam1 ? 0 : 1);
                whose = std::format("{}'s ", team);
                json["team"] = team;
            }

            addEvent(line, std::format("{}objective \"{}\": {}", whose, line.Name, line.State), json);
        }

        /// <summary>One of the mission's own events: that it happened, or what kept it from it.</summary>
        void tellMissionEvent(const MCTrialLine& line)
        {
            const auto place = static_cast<size_t>(line.Number.value_or(0));

            // The game plays the mission as it was built, and its text may have changed since.
            if (place >= _mission.Events.size())
            {
                return;
            }

            const MCMissionEvent& event = _mission.Events[place];
            const bool isNever = line.State == MCTrialState::Never;
            const std::vector<MCEventCondition>& asks = isNever ? event.When : event.OnlyIf;
            const auto asked = static_cast<size_t>(line.Condition.value_or(0));
            MCOrderedJson json = {{"what", "event"}, {"name", event.Name}, {"state", line.State}};
            std::string untrue;

            if (asked > 0 && asked <= asks.size())
            {
                json["untrue"] = MCConditionJson(asks[asked - 1], _mission.Kind);
                untrue = MCEventSentence(asks[asked - 1], _mission);
            }

            if (isNever)
            {
                json.erase("what");
                _report.json["never happened"].push_back(std::move(json));
                _never += std::format("  \"{}\": {}\n", event.Name,
                                      untrue.empty() ? "its \"only if\" stopped it each time"
                                                     : std::format("still waiting for this: {}.", untrue));
                return;
            }

            addEvent(line,
                     line.State == MCTrialState::Happened
                         ? std::format("event \"{}\" happened", event.Name)
                         : std::format("event \"{}\" was stopped by its \"only if\", as this wasn't so: {}.",
                                       event.Name, untrue),
                     json);
        }

        void tellResult(const MCTrialLine& line)
        {
            const int32_t result = line.Number.value_or(0);
            const std::string_view what = _map.isMatchMap()      ? (result == TEAM_1_WON   ? "team 1 won"
                                                                    : result == TEAM_2_WON ? "team 2 won"
                                                                                           : "a draw")
                                          : result >= LOWEST_WON ? "the mission was won"
                                                                 : "the mission was lost";
            _report.json["result"] = what;
            addEvent(line,
                     std::format("The mission's script ended it: {}.{}", what,
                                 _map.isMatchMap() ? " A match with players would be over; the trial plays on." : ""),
                     {{"what", "result"}, {"result", what}});
        }

        void tellEnd(const MCTrialLine& line)
        {
            MCOrderedJson json = MCOrderedJson::object();
            const std::string name = nameOf(line, json);
            const int32_t went = line.Went.value_or(0);
            json["state"] = line.State;
            json["went"] = went;
            std::string at;

            if (line.Cell.has_value())
            {
                json["cell"] = cellJson((*line.Cell)[0], (*line.Cell)[1]);
                at = std::format(" at {}", cellText((*line.Cell)[0], (*line.Cell)[1]));
            }

            _report.json["units"].push_back(std::move(json));

            if (line.State == MCTrialState::InPlay && went < CELLS_STILL)
            {
                _still.push_back(name);
                return;
            }

            _ends += std::format("  {}: {}{}, went {}\n", name, line.State, at,
                                 counted(static_cast<size_t>(went), "cell", "cells"));
        }

        void finish(const Trial& trial)
        {
            const bool isWhole = _endedAt.has_value();
            const std::string length = counted(static_cast<size_t>(_minutes), "minute", "minutes");
            std::string head = std::format(
                "{}: played for {} of the mission's time.\n", _open.name,
                isWhole ? clockText(*_endedAt).substr(clockText(*_endedAt).find_first_not_of(' ')) : length);
            _report.json["ended"] = isWhole;

            if (isWhole)
            {
                _report.json["played"] = *_endedAt;
            }
            else
            {
                const std::string why = trial.isStuck       ? "it took far too long, and was ended"
                                        : !_stopped.empty() ? _stopped
                                                            : "the game ended without a word";
                head = std::format("{}: the game stopped{}: {}\n", _open.name,
                                   _hasStarted ? " as it played" : " before the mission began", why);
                _report.json["stopped"] = why;
                _report.end = CommandEnd::Mistakes;

                if (_stopped.empty() && !trial.log.empty())
                {
                    _report.json["log"] = trial.log;
                    head += "The end of its log:\n";
                    std::ranges::for_each(trial.log, [&head](const std::string& line) { head += "  " + line + "\n"; });
                }
            }

            _report.text = head;

            if (_hasStarted)
            {
                _report.text += std::format("{}  The mission began, with {}{}.\n", clockText(0.0),
                                            counted(_started, "unit", "units"),
                                            _waiting == 0 ? "" : std::format(" and {} to come", _waiting));
            }

            _report.text += _lines;

            if (_events > EVENTS_SHOWN)
            {
                _report.text += std::format("And {} more: --json has them all.\n", _events - EVENTS_SHOWN);
            }

            if (_trees > 0)
            {
                _report.json["trees destroyed"] = _trees;
                _report.text += std::format("{} destroyed.\n", counted(_trees, "tree was", "trees were"));
            }

            if (!_never.empty())
            {
                _report.text += "\nEvents that never happened:\n" + _never;
            }

            if (!_ends.empty())
            {
                _report.text += "\nAt the end:\n" + _ends;
            }

            if (!_still.empty())
            {
                std::string names;

                for (size_t i = 0; i < (std::min)(_still.size(), STILL_SHOWN); i++)
                {
                    names += (i == 0 ? "" : ", ") + _still[i];
                }

                _report.text += std::format(
                    "\n{} never moved: {}{}\n", counted(_still.size(), "unit", "units"), names,
                    _still.size() > STILL_SHOWN ? std::format(" and {} more", _still.size() - STILL_SHOWN) : ".");
            }
        }

        CommandMap& _open;
        EditorMap& _map;
        int32_t _minutes;
        MCMissionSource _mission;
        /// <summary>The map's units and things by their part numbers in play.</summary>
        std::map<int32_t, const EditorObject*> _pieces;
        CommandReport _report;
        bool _hasStarted = false;
        size_t _started = 0;
        size_t _waiting = 0;
        size_t _events = 0;
        size_t _trees = 0;
        /// <summary>
        /// The lines of what happened, of the mission's events that never did and of the units at the end; and those that
        /// never moved.
        /// </summary>
        std::string _lines;
        std::string _never;
        std::string _ends;
        std::vector<std::string> _still;
        std::optional<double> _endedAt;
        std::string _stopped;
    };

    /// <summary>The map the options name, played with nobody at the controls.</summary>
    CommandReport playMap(const CommandOptions& options)
    {
        CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(options.name, options.solo);

        if (!open)
        {
            return CommandReport::notRun(open.error());
        }

        if ((*open)->own)
        {
            if (const std::optional<std::string> why = whyMapNotBuilt((*open)->name.c_str()); why.has_value())
            {
                return CommandReport::notRun(*why);
            }
        }

        if (options.attack && (*open)->map().isMatchMap())
        {
            return CommandReport::notRun(std::format(
                "{} is a match map: it plays with the map's own units alone, so no force is there to --attack.",
                (*open)->name));
        }

        const CommandResult<Trial> trial = played(**open, options);
        return trial ? TrialTeller(**open, options).tell(*trial) : CommandReport::notRun(trial.error());
    }
}

void setMapCommandGame(const std::filesystem::path& program)
{
    gameProgram() = program;
}

CommandReport playCommand(const CommandOptions& options)
{
    // A campaign's first mission is where it starts.
    if (isCommandCampaign(options.name))
    {
        CommandResult<CommandCampaign> campaign = readCommandCampaign(options.name);

        if (!campaign)
        {
            return CommandReport::notRun(campaign.error());
        }

        if (!campaign->mistakes.empty())
        {
            return campaignReport(*campaign);
        }

        // That mission alone looked at, as the campaign is: the others aren't played.
        CommandOptions first = options;
        first.name = MCCampaignMissions(campaign->source.Operations).front();
        first.solo = true;
        campaign->source.Operations = {{.Name = {}, .Missions = {first.name}}};
        openCampaignMissions(*campaign, false, {});
        return campaign->mistakes.empty() ? playMap(first) : campaignReport(*campaign);
    }

    return playMap(options);
}
