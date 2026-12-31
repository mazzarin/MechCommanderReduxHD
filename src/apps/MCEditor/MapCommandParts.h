#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "EditorHdPictures.h"
#include "MapCommand.h"
#include "MapDocument.h"
#include "MissionForce.h"
#include "TileLibrary.h"
#include "logistics/MCModPackage.h"
#include "mission/MCCampaignSource.h"
#include "mission/MCMissionSource.h"

class EditorMap;
class EditorObject;
struct EditorTile;

// The map command's parts (MapCommand.h): each verb's file includes this, and nothing else does.

/// <summary>How a command ended: its exit code.</summary>
enum class CommandEnd : int
{
    Done = 0,
    /// <summary>The map has mistakes that stop a save.</summary>
    Mistakes = 1,
    /// <summary>The command couldn't run.</summary>
    NotRun = MAP_COMMAND_NOT_RUN,
};

/// <summary>What a command says, both ways it can: all of it in UTF-8.</summary>
struct CommandReport
{
    CommandEnd end = CommandEnd::Done;
    std::string text;
    MCOrderedJson json = MCOrderedJson::object();

    /// <summary>A command that couldn't run, and why.</summary>
    static CommandReport notRun(const std::string& why);
};

/// <summary>Why a step of a command couldn't be done, a sentence in UTF-8; or what it made.</summary>
template <typename T> using CommandResult = std::expected<T, std::string>;

/// <summary>Map cells from one corner to another, both in it.</summary>
struct CellArea
{
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;

    bool contains(int32_t col, int32_t row) const { return col >= left && col <= right && row >= top && row <= bottom; }
    bool operator==(const CellArea&) const = default;
};

/// <summary>The most of a new map its water, forests or hills may cover.</summary>
inline constexpr int32_t PERCENT_MOST = 100;

/// <summary>The minutes play plays without --minutes.</summary>
inline constexpr int32_t MINUTES_PLAYED = 5;

/// <summary>What a command line asks for.</summary>
struct CommandOptions
{
    std::string verb;
    /// <summary>The map's name; for add the package's file or folder.</summary>
    std::string name;
    /// <summary>edit's list of changes: a file, or "-" for the standard input.</summary>
    std::string list;
    bool json = false;
    bool solo = false;
    bool types = false;
    bool attack = false;
    /// <summary>campaign's: its missions that aren't as their texts say are built first.</summary>
    bool build = false;
    /// <summary>How long play plays, in minutes of the mission's own time.</summary>
    int32_t minutes = MINUTES_PLAYED;
    std::optional<MCMapCell> at;
    std::optional<int32_t> size;
    std::string out;
    std::string ground;
    std::string from;
    /// <summary>pack's: who made the map, and the package's version.</summary>
    std::string author;
    std::string version;
    int32_t water = 0;
    int32_t forest = 0;
    int32_t hills = 0;
    int32_t seed = 1;
    /// <summary>The words after those its verb needs (CommandVerb::mayTake).</summary>
    std::vector<std::string> more;
    /// <summary>The folder the command was started in: a file named without its folder is there.</summary>
    std::filesystem::path startFolder;
};

/// <summary>What a verb takes besides --json: its words, its options, and a list of changes.</summary>
struct CommandVerb
{
    std::string_view name;
    CommandReport (*run)(const CommandOptions&);
    std::vector<std::string_view> options;
    bool takesList = false;
    /// <summary>What its first word is; empty for a verb that takes none.</summary>
    std::string_view takes = "a map's name";
    /// <summary>How many more words it may have, which it doesn't need.</summary>
    size_t mayTake = 0;

    size_t words() const { return (takes.empty() ? 0 : 1) + (takesList ? 1 : 0); }
};

/// <summary>A command: what starts it, what it works on, its own help and its verbs.</summary>
struct CommandSet
{
    std::string_view option;
    std::string_view thing;
    std::string_view usage;
    std::vector<CommandVerb> verbs;
};

/// <summary>Runs the verb of <paramref name="commands"/> that <paramref name="arguments"/> start with.</summary>
CommandReport runCommandSet(const CommandSet& commands, std::span<const std::string> arguments);

/// <summary>A message the editor showed, in UTF-8, and what a question of its was answered.</summary>
struct SaidMessage
{
    std::string text;
    std::string answer;
};

/// <summary>What the editor has said since this was last asked.</summary>
std::vector<SaidMessage> takeSaid();
/// <summary>Adds <paramref name="said"/> to a report: nothing the editor says or asks passes unseen.</summary>
void addSaid(CommandReport& report, const std::vector<SaidMessage>& said);

/// <summary>
/// The command's document: a save has Redux HD's own pictures of the map drawn, as the editor's, and here waits for them.
/// </summary>
class CommandDocument : public MapDocument
{
public:
    /// <summary>
    /// The mission a new map gets, which isn't built yet: its text, and its own script and its units' files, copies of
    /// another's.
    /// </summary>
    struct NewMission
    {
        std::string text;
        /// <summary>The script that comes with a copy; none for a map without one.</summary>
        std::optional<std::vector<uint8_t>> script;
        /// <summary>Those of its units and pilots that only the map it's made from has, an added one.</summary>
        std::vector<OwnFile> files;
    };

    std::vector<EditorSaveFile> filesOfSave(const CString& path, bool withMission, MissionSave save) override;
    /// <summary>Has the pictures the last save asked for drawn and written, or an earlier save's removed.</summary>
    /// <returns>What there is to tell of them, in sentences.</returns>
    std::vector<std::string> finishPictures();

    /// <summary>What the next save writes with the map, or not at all.</summary>
    std::optional<NewMission> newMission;

protected:
    void drawHdPictures(const CString& base) override;
    bool writeSave(const CString& path, bool withMission, MissionSave save) override;

private:
    OwnPictures _pictures;
};

/// <summary>The map a command works on, open as Open Map opens it.</summary>
struct CommandMap
{
    /// <summary>This command's turn to write the map, let go last or as the program ends, however it ends.</summary>
    MapTurn turn;
    CommandDocument document;
    /// <summary>Its name, in lower case: its files', or for a mission of the game's its room file's.</summary>
    std::string name;
    /// <summary>What a command finds it by: its name, or its save's file where another map has the name too.</summary>
    std::string called;
    /// <summary>
    /// Whether it's a map of the player's own, with files to write: not one of the game's archives', nor a mission on
    /// another map's ground.
    /// </summary>
    bool own = false;
    /// <summary>Whether it's one of the game's Maps folder.</summary>
    bool added = false;
    /// <summary>The map whose ground it's on, for a mission on another map's.</summary>
    std::string ground;
    /// <summary>Whether its mission is a text's.</summary>
    bool hasText = false;

    /// <summary>Takes the turn to write the map called so, waiting a little for a command that has it.</summary>
    CommandResult<void> takeTurn(std::string_view mapName);
    EditorMap& map() const { return *document.map; }
    /// <summary>
    /// What Problems shows of it; with a text, also what the text's mission lacks when it's empty yet. If none of it stops a
    /// save, also what the save itself says no to (missionRefusal).
    /// </summary>
    std::vector<MCMapProblem> problems();
    bool hasMission();
    /// <summary>Why a save leaves its mission as it is, a sentence; nothing when it doesn't.</summary>
    std::optional<std::string> whyMissionStays() const;
    /// <summary>
    /// How many mistakes its mission's text has. With any, the mission on the map is the one last saved, not the text's.
    /// </summary>
    size_t mistakes() const { return document.missionText.mistakes.size(); }
    /// <summary>
    /// "yard.mission.json has 1 mistake, so its mission isn't <paramref name="shown"/>: check yard lists them."
    /// </summary>
    std::string whyMissionIsnt(std::string_view shown) const;
    /// <summary>What <see cref="name"/> is called in a sentence.</summary>
    std::string textName() const { return name + MISSION_TEXT_SUFFIX; }
};

/// <summary>Why the folder the command works in isn't a game's, a sentence; nothing when it is.</summary>
std::optional<std::string> whyNotGameFolder();
/// <summary>The editor's library and missions, open, and no map yet.</summary>
CommandResult<std::unique_ptr<CommandMap>> startEditor();
/// <summary>
/// The map <paramref name="name"/>, in any case, with its mission. One that hasn't a mission to say which it is opens as a
/// match map, or with <paramref name="solo"/> as a single-player one. To write it, its turn is taken first.
/// </summary>
CommandResult<std::unique_ptr<CommandMap>> openCommandMap(const std::string& name, bool solo = false,
                                                          bool toWrite = false);

/// <summary>What a save wrote, by the files' paths in the game's folder, and what there is to tell of it.</summary>
struct SavedFiles
{
    std::vector<std::string> written;
    std::vector<std::string> notes;
};

/// <summary>
/// Saves the map, with its mission or alone, unless another program has written it since it was opened. A save that stops
/// part way leaves all as it was.
/// </summary>
CommandResult<SavedFiles> saveCommandMap(CommandMap& open, bool withMission);

/// <summary>
/// Why no command writes or packs <paramref name="open"/>, whose file of objects ended too soon: no one sees what's missing
/// (MapDocument::areObjectsLost). Nothing when it's whole.
/// </summary>
std::optional<std::string> whyObjectsLost(const CommandMap& open);

/// <summary>A campaign of the map maker's: its text, and what its missions are in the game's folder.</summary>
struct CommandCampaign
{
    /// <summary>Its text's file's name without .campaign.json, in small letters, and its package's files'.</summary>
    std::string name;
    MCCampaignSource source;
    /// <summary>Whether its first mission is on Cermak's ground, Desperate Measures'.</summary>
    bool expansion = false;
    /// <summary>What's wrong with it, by its text's lines.</summary>
    std::vector<MCTextMistake> mistakes;
    std::vector<MCTextPlace> missionPlaces;
    /// <summary>The missions built on the way, and what else there is to tell.</summary>
    std::vector<std::string> built;
    std::vector<std::string> notes;
    /// <summary>Why a mission couldn't be built that has no mistake: a file that couldn't be written.</summary>
    std::optional<std::string> notRun;
    /// <summary>Why a mission can't be played as it is: its files aren't what its text says, or aren't there.</summary>
    std::optional<std::string> notBuilt;
};

/// <summary>Whether <paramref name="name"/> is a campaign's: there's a text of one by it.</summary>
bool isCommandCampaign(const std::string& name);
/// <summary>Reads campaign <paramref name="name"/>'s text, and nothing of its missions.</summary>
CommandResult<CommandCampaign> readCommandCampaign(const std::string& name);
/// <summary>
/// Opens each mission of <paramref name="campaign"/> in turn, built first with <paramref name="build"/> when it isn't as its
/// text says, and gives it to <paramref name="visit"/>, if any, with whether it's the first. What's wrong is added to the
/// campaign's mistakes.
/// </summary>
void openCampaignMissions(CommandCampaign& campaign, bool build,
                          const std::function<CommandResult<void>(CommandMap&, bool)>& visit);
/// <summary>What's to say of a campaign: its mistakes, or its missions in order.</summary>
CommandReport campaignReport(const CommandCampaign& campaign);

/// <summary>The cells of --at and --size on <paramref name="map"/>: all of it without them.</summary>
CommandResult<CellArea> areaOf(const EditorMap& map, const CommandOptions& options);

/// <summary>The editor's own text (Windows-1252) in UTF-8.</summary>
std::string utf8(const char* text);
std::string cellText(int32_t col, int32_t row);
MCOrderedJson cellJson(int32_t col, int32_t row);
/// <summary>The file or folder <paramref name="file"/> names from where the command was started.</summary>
std::filesystem::path pathFrom(const CommandOptions& options, const std::string& file);
/// <summary>A path as the reports have it: UTF-8, with / between folders.</summary>
std::string pathText(const std::filesystem::path& path);
/// <summary>The player's folder (setMapCommandPlayer); empty when it isn't known.</summary>
const std::filesystem::path& commandPlayerFolder();
/// <summary>A file's size in a sentence: "12 KB".</summary>
std::string sizeText(uintmax_t bytes);
/// <summary>"1 tree", "2 trees".</summary>
std::string counted(size_t count, std::string_view one, std::string_view many);
/// <summary>The map's sides' names, as the mission's text has them.</summary>
std::string_view sideName(const EditorMap& map, int32_t side);
/// <summary>The name of a team's zones and objectives; a single-player mission has the player's alone.</summary>
std::string teamName(const EditorMap& map, size_t team);
/// <summary>The nearest of <paramref name="words"/> to <paramref name="typed"/>, as a question to end a sentence with.</summary>
std::string didYouMean(std::string_view typed, const std::vector<std::string>& words);
/// <summary>Whether <paramref name="a"/> and <paramref name="b"/> are one word, in any case.</summary>
bool isSameName(std::string_view a, std::string_view b);
/// <summary>A name of the library's in UTF-8, without the spaces a few end in.</summary>
std::string trimmedName(const char* name);
/// <summary>The name of an object's type, a building's or a tree's, as the palette has it.</summary>
std::string typeName(uint32_t id);
/// <summary>Whether an object is a tree on its own.</summary>
bool isSingleTree(const EditorObject& object);

/// <summary>Whether a tile's corner is water: the lowest ground is, and a lake above it.</summary>
bool hasWaterAt(const EditorTile& tile, int32_t corner);
bool hasWater(const EditorTile& tile);
/// <summary>The ground most of a tile is (TerrainTexture), and the palette's name for one.</summary>
uint8_t groundOf(const EditorTile& tile);
std::string groundName(uint8_t texture);
/// <summary>
/// What laidOn calls the game's own overlays that the list of tiles has no kinds for (EB-210), after the OverlayKind
/// that have one: where a dirt road ends at a paved one, and any other.
/// </summary>
enum UnlistedKind : int32_t
{
    LAID_ROAD_END = OVERLAY_KINDS,
    LAID_OTHER
};

/// <summary>
/// The kind of what's laid on a tile (OverlayKind, UnlistedKind), by its first corner that has one, and a kind's name.
/// </summary>
int32_t laidOn(const EditorTile& tile);
std::string laidName(int32_t kind);

/// <summary>
/// The cells units can't go to from the map's edge inwards, row by row: a map's corners are past where the game lets
/// anything move. Empty when that can't be worked out.
/// </summary>
std::vector<bool> offLimitsOf(CommandMap& open);

/// <summary>The map's problems added to a report.</summary>
/// <returns>Whether one of them stops a save.</returns>
bool addProblems(CommandReport& report, CommandMap& open);
/// <summary>What a save wrote, added to a report.</summary>
void addWritten(CommandReport& report, const SavedFiles& saved);
/// <summary>Why nothing is written to <paramref name="open"/>, which isn't the map maker's own (CommandMap::own).</summary>
std::string whyMapStays(const CommandMap& open);

// The verbs.
CommandReport checkCommand(const CommandOptions& options);
CommandReport buildCommand(const CommandOptions& options);
CommandReport newCommand(const CommandOptions& options);
CommandReport readCommand(const CommandOptions& options);
CommandReport showCommand(const CommandOptions& options);
CommandReport pictureCommand(const CommandOptions& options);
CommandReport editCommand(const CommandOptions& options);
CommandReport playCommand(const CommandOptions& options);
CommandReport campaignCommand(const CommandOptions& options);
CommandReport packCommand(const CommandOptions& options);
CommandReport addCommand(const CommandOptions& options);
CommandReport removeCommand(const CommandOptions& options);
CommandReport listCommand(const CommandOptions& options);

// The mod command's (MOD_COMMAND_OPTION).
const CommandSet& modCommands();
CommandReport modCheckCommand(const CommandOptions& options);
CommandReport modListCommand(const CommandOptions& options);
CommandReport modAddCommand(const CommandOptions& options);
CommandReport modRemoveCommand(const CommandOptions& options);
CommandReport modPackCommand(const CommandOptions& options);

/// <summary>The game's own files, which a mod is read against; or why they can't be read.</summary>
CommandResult<MCModBase> openModBase();
/// <summary>"Faster Maxim 1.2, by Wren".</summary>
std::string modText(const MCModPackage::MCFacts& facts);
MCOrderedJson modJson(const MCModPackage::MCFacts& facts);
/// <summary>
/// Adds what the game leaves out of a mod to a report, each line after <paramref name="indent"/>, and to the mod's
/// <paramref name="json"/>.
/// </summary>
void addLeftOut(CommandReport& report, MCOrderedJson& json, const std::vector<MCModPackage::MCLeftOut>& leftOut,
                std::string_view indent);
/// <summary>The same of the mod's files without some of the game's values (<see cref="MCModRead::Lacking"/>).</summary>
void addLacking(CommandReport& report, MCOrderedJson& json, const std::vector<MCModPackage::MCLeftOut>& lacking,
                std::string_view indent);
