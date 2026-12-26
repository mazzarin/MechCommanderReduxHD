// Port-only (Redux HD): what the map editor's windows show and decide, apart from any window (the menus out of
// MCEditor.rc, Map Features, the Save box's names, the tactical map's places), and the window of the systems without MFC
// (src/apps/MCEditor/window), run unseen by a script. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/MapFeaturesModel.h"
#include "../../MCEditor/MapListText.h"
#include "../../MCEditor/MapView.h"
#include "../../MCEditor/PlaceObjectTool.h"
#include "../../MCEditor/RotateTool.h"
#include "../../MCEditor/SaveName.h"
#include "../../MCEditor/TacticalMapShape.h"
#include "../../MCEditor/window/MenuModel.h"
#include "../../MCEditor/window/WindowProgram.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    /// <summary>The menus as text, an item a line under its menu's name, "-" for a line between groups.</summary>
    std::string TextOf(const std::vector<MenuEntry>& entries, const std::string& path = "")
    {
        std::string text;

        for (const MenuEntry& entry : entries)
        {
            text += entry.kind == MenuEntry::Kind::Separator ? path + "-\n" : path + entry.text + "\n";
            text += TextOf(entry.entries, path + entry.text + " > ");
        }

        return text;
    }

    bool HasAny(uint32_t)
    {
        return true;
    }
}

/// <summary>
/// The menus are Windows' own, with the Mission menu of the map open; one without some of the commands has no line about
/// nothing, nor an empty menu.
/// </summary>
TEST_CASE("Editor window: the menus are the resource script's, without what the window can't do")
{
    const std::vector<MenuEntry> match = menuBarOf(true, HasAny);
    std::string names;

    for (const MenuEntry& menu : match)
    {
        names += menu.text + "\n";
    }

    CHECK_EQ(names, std::string("File\nEdit\nView\nMission\nTools\nHelp\n"));
    CHECK(TextOf(match).contains("File > Open...\n"));
    CHECK(TextOf(match).contains("Mission > Settings - Team 2\n"));
    CHECK(!TextOf(menuBarOf(false, HasAny)).contains("Mission > Settings - Team 2\n"));
    // No mark of a letter, and no shortcut in a text.
    CHECK(!TextOf(match).contains('&'));
    CHECK(!TextOf(match).contains('\t'));

    const auto hasFew = [](uint32_t command)
    { return command == ID_FILE_OPEN || command == ID_FILE_SAVE_MAP_ONLY || command == ID_MISSION_TIME_OF_DAY_DUSK; };
    CHECK_EQ(TextOf(menuBarOf(false, hasFew)),
             std::string("File\nFile > Open...\nFile > -\nFile > Save Map Only\nMission\n"
                         "Mission > Time of Day\nMission > Time of Day > Dusk\n"));
    CHECK_EQ(TextOf(popupMenuOf(IDR_BUILDING_POPUP,
                                [](uint32_t command) { return command == ID_ENEMY || command == ID_EDIT_CUT; })),
             std::string("Enemy\n-\nCut\n"));
    CHECK(menuBarOf(false, [](uint32_t) { return false; }).empty());
}

/// <summary>A key does the command of its shortcut, with just what is held; a character does whatever types it.</summary>
TEST_CASE("Editor window: the keys do the resource script's shortcuts")
{
    CHECK_EQ(commandOfKey('z', 'z', true, false, false), std::optional<uint32_t>(ID_UNDO));
    CHECK_EQ(commandOfKey('v', 'v', true, false, false), std::optional<uint32_t>(ID_EDIT_PASTE));
    CHECK_EQ(commandOfKey('v', 'V', true, true, false), std::optional<uint32_t>(ID_EDIT_PASTE_NO_GROUND));
    CHECK(!commandOfKey('z', 'z', true, false, true).has_value());
    // "+" is on another key, with Shift or without, from one keyboard to another.
    CHECK_EQ(commandOfKey('=', '+', false, true, false), commandOfKey('+', '+', false, false, false));
    CHECK(commandOfKey('=', '+', false, true, false).has_value());

    const std::optional<MenuShortcut> undo = shortcutOf(ID_UNDO);
    REQUIRE(undo.has_value());
    CHECK(shortcutText(*undo).ends_with("+Z"));
    CHECK(undo->withCommand);
    CHECK(!shortcutOf(ID_FILE_SAVE_AS).has_value());
}

/// <summary>
/// A map maker's map can't have a name of the game's own, nor one the game's files can't; one a map of theirs has is asked
/// about.
/// </summary>
TEST_CASE("Editor window: a name to save a map by is refused, asked about or taken")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("save-name");
    game.TakeMapArchive();
    game.TakeStockMap("Achilles");
    std::filesystem::rename(game.TerrainFolder() / "Achilles.fit", game.TerrainFolder() / "mine.fit");
    const auto refusal = [](const char* name) { return std::string(saveNameOf(name).refusal.GetString()); };

    CHECK(refusal("").contains("name"));
    CHECK(refusal("m0102").contains("m0102"));
    CHECK(refusal("two words").contains("paces"));
    CHECK(refusal("a.b").contains('.'));
    CHECK(!refusal("1st").empty());

    for (const char* name : {"", "m0102", "two words", "a.b", "1st"})
    {
        CHECK(saveNameOf(name).path.IsEmpty());
    }

    const SaveName fresh = saveNameOf("fresh_1");
    CHECK(fresh.refusal.IsEmpty());
    CHECK(fresh.question.IsEmpty());
    CHECK(std::string(fresh.path.GetString()).ends_with("fresh_1.fit"));

    const SaveName taken = saveNameOf("mine");
    CHECK(!taken.path.IsEmpty());
    CHECK(std::string(taken.question.GetString()).contains("mine"));
}

/// <summary>What the Open box says of a map, and what its search finds it by.</summary>
TEST_CASE("Editor window: the Open box tells whose a map is, what its mission is and its size")
{
    constexpr int32_t Largest = 240;
    const MapListing ground{.name = "mine", .own = true, .tiles = Largest};
    const MapListing match{.name = "bakwoods", .match = true, .tiles = Largest};
    const MapListing added{.name = "arena", .added = true, .match = false};
    CHECK(mapKindText(ground) != mapKindText(match));
    CHECK(mapKindText(match) != mapKindText(added));
    CHECK(mapOwnerText(ground) != mapOwnerText(match));
    CHECK(mapOwnerText(match) != mapOwnerText(added));
    CHECK(std::string(mapSizeText(match).GetString()).contains("240"));

    for (const CString& part : {mapKindText(match), mapOwnerText(match), match.name, mapSizeText(match)})
    {
        CHECK(std::string(mapSearchText(match).GetString()).contains(part.GetString()));
    }
}

namespace
{
    /// <summary>Takes the pieces picked, as the view does: one at a time.</summary>
    class PickedPieces final : public PieceTaker
    {
    public:
        void takePiece(UINT command) override
        {
            Command = command;
            Id = NoPiece;
        }

        void takeBuilding(int32_t id, int32_t side) override
        {
            Command = 0;
            Id = id;
            Side = side;
        }

        void takeUnit(int32_t id, int32_t sideAndVariant) override { takeBuilding(id, sideAndVariant); }

        CommandState stateOfPiece(UINT command) override
        {
            const auto isIt = [&](const MapFeaturesModel::Tile& tile)
            {
                return tile.piece.command == command && Id != NoPiece && tile.piece.art.id == static_cast<uint32_t>(Id);
            };

            return {.isChecked = Command == command || std::ranges::any_of(Model->tiles(), isIt)};
        }

        static constexpr int32_t NoPiece = -1;
        const MapFeaturesModel* Model = nullptr;
        UINT Command = 0;
        int32_t Id = NoPiece;
        int32_t Side = NoPiece;
    };
}

/// <summary>
/// Map Features' pages, a building picked and its side changed, and a search through every page, whose match is picked on
/// its own.
/// </summary>
TEST_CASE("Editor window: Map Features lists, finds and picks what can be placed")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-features");
    game.TakeStockMap("Achilles");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath("Achilles"), true));
    PickedPieces taker;
    MapFeaturesModel model(taker);
    taker.Model = &model;
    model.start(true);

    CHECK(model.page() == PiecePage::Terrains);
    CHECK(!model.tiles().empty());
    CHECK(model.kinds().empty());
    CHECK(!model.showsChoices());
    model.pick(0);
    CHECK_EQ(taker.Command, model.tiles().front().piece.command);
    CHECK(model.tiles().front().isPicked);

    const uint64_t before = model.listing();
    model.showPage(PiecePage::Buildings);
    CHECK(model.listing() != before);
    CHECK_EQ(taker.Command, UINT{0});
    CHECK(model.kinds().size() > 1);
    REQUIRE(!model.tiles().empty());
    REQUIRE(!model.sides().empty());
    model.pick(0);
    CHECK_EQ(static_cast<uint32_t>(taker.Id), model.tiles().front().piece.art.id);
    CHECK_EQ(taker.Side, model.side());
    model.setSide(model.sides().back().value);
    CHECK_EQ(taker.Side, model.sides().back().value);
    model.pick(0);
    CHECK_EQ(taker.Id, PickedPieces::NoPiece);

    model.search("turret");
    CHECK(model.isSearching());
    REQUIRE(!model.found().empty());
    CHECK(!model.showsChoices());
    size_t grouped = 0;

    for (const MapFeaturesModel::Group& group : model.groups())
    {
        CHECK_EQ(group.first, grouped);
        grouped += group.count;
    }

    CHECK_EQ(grouped, model.found().size());
    model.pickFound(0);
    CHECK(model.page() == model.found().front().piece.page);
    CHECK(model.found().front().isPicked);
    CHECK(model.showsChoices());
    model.search("nothing is called this");
    CHECK(model.found().empty());
    model.search("");
    CHECK(!model.isSearching());
}

/// <summary>
/// The tactical map fills its pane without another shape, and a click on it puts the view's outline round the place
/// clicked.
/// </summary>
TEST_CASE("Editor window: a click on the tactical map centres the view there")
{
    constexpr SIZE Map = {180, 184};
    constexpr RECT Pane = {10, 10, 310, 210};
    const RECT place = tacticalMapPlace(Map, Pane);
    CHECK_EQ(place.top, Pane.top);
    CHECK_EQ(place.bottom, Pane.bottom);
    CHECK_EQ(place.left - Pane.left, Pane.right - place.right);
    CHECK((place.right - place.left) * Map.cy / Map.cx <= place.bottom - place.top + 1);
    const RECT none = tacticalMapPlace(Map, RECT{10, 10, 10, 10});
    CHECK_EQ(none.right - none.left, LONG{0});

    constexpr RECT View = {40, 40, 80, 60};
    constexpr POINT Click = {150, 100};
    const POINT target = tacticalTarget(Click, View, Map, place);
    const RECT outline = tacticalOutline(
        {target.x, target.y, target.x + View.right - View.left, target.y + View.bottom - View.top}, Map, place);
    CHECK(outline.left < Click.x && Click.x < outline.right);
    CHECK(outline.top < Click.y && Click.y < outline.bottom);
}

namespace
{
    /// <summary>The map maker's map the window's tests change.</summary>
    constexpr std::string_view OwnMap = "mine";
    /// <summary>The cells a building is put on and moved to, and one more's, near the middle where the view starts.</summary>
    constexpr POINT Placed = {180, 180};
    constexpr POINT Moved = {189, 180};
    constexpr POINT Erased = {174, 186};

    /// <summary>Its mission.</summary>
    constexpr std::string_view OwnMission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The plant.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [160, 250] } },
  "objectives": {
    "team 1": [{ "do": "destroy buildings", "targets": ["plant"] }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>Makes <see cref="OwnMap"/> in <paramref name="game"/>, flat and empty but for its mission's plant.</summary>
    void MakeOwnMap(const MCEditorTestGame& game)
    {
        const MCMissionReading reading = MCReadMission(OwnMission);
        MapDocument document;
        MCEditorPlay::MakeMap(document, reading.Mission);
        REQUIRE_EQ(
            MCEditorPlay::LinesOf(reading.Mistakes) + MCEditorPlay::LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        REQUIRE(document.saveAll(game.MapPath(OwnMap), true));
        REQUIRE_EQ(MCEditorTestGame::Said(), "");
    }

    /// <summary>
    /// Runs the window by <paramref name="script"/> on the game in <paramref name="game"/>, unseen, and checks that every
    /// step went well.
    /// </summary>
    std::string RunWindow(const MCEditorTestGame& game, const std::string& script)
    {
        const std::filesystem::path file = game.DataFolder() / "window.txt";
        MCEditorTestFiles::WriteBytes(file, script);
        std::ostringstream said;
        constexpr int32_t Width = 1200;
        constexpr int32_t Height = 900;
        const int end =
            runEditorWindow({.script = file, .size = std::pair(Width, Height), .scale = 1.0f, .isDark = true}, said);
        CHECK_EQ(said.str(), std::string());
        CHECK_EQ(end, 0);
        return said.str();
    }

    /// <summary>
    /// The bytes of each file a save writes of <see cref="OwnMap"/> and its mission, but for Redux HD's own pictures, drawn
    /// by the window alone, and the tiles to read ahead (.pre), which are those the program has used since it started.
    /// </summary>
    std::map<std::string, std::string> FilesOf(const MCEditorTestGame& game)
    {
        constexpr std::string_view Left[] = {".hd", ".pre"};
        std::map<std::string, std::string> files;

        for (const std::filesystem::path& folder : {game.TerrainFolder(), game.DataFolder() / "Missions"})
        {
            for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(folder))
            {
                if (entry.is_regular_file() && !std::ranges::contains(Left, entry.path().extension().string()))
                {
                    files.emplace(entry.path().lexically_relative(game.DataFolder()).string(),
                                  MCEditorTestFiles::Bytes(entry.path()));
                }
            }
        }

        return files;
    }

    /// <summary>A step of a tool, as the view has it end once the button is let go.</summary>
    template <typename Tool, typename Use> void UseTool(EditorMap& map, Tool tool, const Use& use)
    {
        tool.begin(map);
        CHECK(use(tool));
        const std::unique_ptr<EditorAction> undo(tool.end());
        CHECK(undo != nullptr);
    }
}

/// <summary>
/// The window opens a map found by its name, puts two buildings on it out of Map Features, moves one, turns it, deletes the
/// other, undoes and redoes, and saves it: the files are, byte for byte, those the editor's own tools and save write for the
/// same changes.
/// </summary>
TEST_CASE_ISOLATED(
    "Editor window: a map changed and saved by the pointer and the keys is as the editor's tools save it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::map<std::string, std::string> byWindow;

    {
        const MCEditorTestGame game("window-saves");
        MakeOwnMap(game);
        const std::map<std::string, std::string> before = FilesOf(game);
        RunWindow(game, std::format("menu File > Open...\n"
                                    "type {0}\n"
                                    "key Enter\n"
                                    "expect title {0}\n"
                                    "expect menu off Edit > Undo\n"
                                    "key Cmd+Shift+F\n"
                                    "type guard house\n"
                                    "click piece Guard House\n"
                                    "click cell {1},{2}\n"
                                    "click cell {5},{6}\n"
                                    "key Esc\n"
                                    "menu Tools > Select\n"
                                    "click cell {1},{2}\n"
                                    "drag cell {1},{2} to cell {3},{4}\n"
                                    "click cell {3},{4} right\n"
                                    "click \"Rotate Building\"\n"
                                    "click cell {5},{6}\n"
                                    "key Del\n"
                                    "key Cmd+Z\n"
                                    "expect menu on Edit > Redo\n"
                                    "key Cmd+Y\n"
                                    "expect menu off Edit > Redo\n"
                                    "key Cmd+S\n"
                                    "expect status {0}\n",
                                    OwnMap, Placed.x, Placed.y, Moved.x, Moved.y, Erased.x, Erased.y));
        byWindow = FilesOf(game);
        CHECK(byWindow != before);
    }

    const MCEditorTestGame game("window-tools");
    MakeOwnMap(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
    EditorMap& map = *document.map;
    PickedPieces taker;
    MapFeaturesModel model(taker);
    taker.Model = &model;
    model.start(true);
    model.search("guard house");
    const auto found = std::ranges::find_if(model.found(), [](const MapFeaturesModel::Tile& tile)
                                            { return tile.piece.name.CompareNoCase("Guard House") == 0; });
    REQUIRE(found != model.found().end());
    model.pickFound(static_cast<size_t>(found - model.found().begin()));
    const auto id = static_cast<uint32_t>(taker.Id);

    for (const POINT& cell : {Placed, Erased})
    {
        UseTool(map, PlaceObjectTool(id, taker.Side, false),
                [&](PlaceObjectTool& tool) { return tool.placeAt(map, cell.x, cell.y); });
    }

    REQUIRE(map.moveObject(*map.objectCoveringCell(Placed.x, Placed.y), Moved.x, Moved.y));
    UseTool(map, RotateTool(1),
            [&](RotateTool& tool) { return tool.rotateObject(map, *map.objectCoveringCell(Moved.x, Moved.y)); });
    REQUIRE(map.removeObject(*map.objectCoveringCell(Erased.x, Erased.y), false));
    REQUIRE(document.saveAll(game.MapPath(OwnMap), true));
    const std::map<std::string, std::string> byTools = FilesOf(game);
    std::string different;

    for (const auto& [name, bytes] : byTools)
    {
        if (!byWindow.contains(name) || byWindow[name] != bytes)
        {
            different += name + "\n";
        }
    }

    CHECK_EQ(different, "");
    CHECK_EQ(byWindow.size(), byTools.size());
}

/// <summary>
/// A map with changes isn't closed or replaced before its map maker has said what becomes of them; a name the Save box
/// can't take is refused, and the box stays.
/// </summary>
TEST_CASE_ISOLATED("Editor window: changes that aren't saved are asked about before the map goes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-asks");
    MakeOwnMap(game);
    const std::map<std::string, std::string> before = FilesOf(game);
    const std::filesystem::path file = game.DataFolder() / "window.txt";
    MCEditorTestFiles::WriteBytes(file, std::format("menu File > Open...\n"
                                                    "type {0}\n"
                                                    "key Enter\n"
                                                    "key Cmd+Shift+F\n"
                                                    "type hangar\n"
                                                    "click piece Hangar\n"
                                                    "click cell {1},{2}\n"
                                                    "answer cancel\n"
                                                    "menu File > Exit\n"
                                                    "expect message Save changes to {0}?\n"
                                                    "expect title {0}\n"
                                                    "menu File > Save As...\n"
                                                    "type two words\n"
                                                    "answer ok\n"
                                                    "key Enter\n"
                                                    "expect message paces\n"
                                                    "key Esc\n"
                                                    "expect title {0}\n"
                                                    "answer no\n"
                                                    "menu File > Exit\n"
                                                    "expect title nothing comes after the window has closed\n",
                                                    OwnMap, Placed.x, Placed.y));
    std::ostringstream said;
    CHECK_EQ(runEditorWindow({.script = file, .scale = 1.0f}, said), 0);
    CHECK_EQ(said.str(), std::format("message: Save changes to {0}?\n"
                                     "message: Spaces cannot be used in file names.\n"
                                     "message: Save changes to {0}?\n",
                                     OwnMap));
    CHECK(FilesOf(game) == before);
}

#endif
