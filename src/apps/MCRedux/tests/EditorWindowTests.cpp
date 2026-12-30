// Port-only (Redux HD): what the map editor's windows show and decide, apart from any window (the menus out of
// MCEditor.rc, Map Features, the Save box's names, the tactical map's places), and the window of the systems without MFC
// (src/apps/MCEditor/window), run unseen by a script. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"
#include "MCTestVersion.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorText.h"
#include "../../MCEditor/MapFeaturesModel.h"
#include "../../MCEditor/MapListText.h"
#include "../../MCEditor/MapView.h"
#include "../../MCEditor/MarkedMatch.h"
#include "../../MCEditor/MissionSettingsEdit.h"
#include "../../MCEditor/PlaceObjectTool.h"
#include "../../MCEditor/RotateTool.h"
#include "../../MCEditor/SaveName.h"
#include "../../MCEditor/TacticalMapShape.h"
#include "../../MCEditor/window/MenuModel.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <span>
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

    // Windows' menu of the maps last opened has a line MFC fills, so the window puts in its own, after Open.
    CHECK(!TextOf(match).contains("Open Recent"));
    std::vector<MenuEntry> withRecent = match;
    addRecentMaps(withRecent, {"mine"});
    CHECK(
        TextOf(withRecent).contains("File > Open...\nFile > Open Recent\nFile > Open Recent > mine\nFile > Save...\n"));
}

/// <summary>
/// While a value is picked on the map for a box, what would open another box or another map, or save without what was
/// changed in the box, waits in both windows; the tools and what only shows something don't.
/// </summary>
TEST_CASE("Editor window: a box's pick on the map keeps the other boxes and the map's file waiting")
{
    const std::string file =
        "File\nFile > New...\nFile > Open...\nFile > Save...\nFile > Save As...\nFile > -\n"
        "File > Write Distribution File...\nFile > Campaign...\nFile > -\nFile > Save Map Only\nFile > -\nFile > Exit\n"
        "Edit\nEdit > Find...\nMission\n";
    const std::string help = "Help\nHelp > About Mission Editor\n";
    CHECK_EQ(TextOf(menuBarOf(true, MapView::waitsForPick)),
             file +
                 "Mission > Objectives - Team 1\nMission > Objectives - Team 2\nMission > Events...\nMission > -\n"
                 "Mission > Description\nMission > -\nMission > Settings - Team 1\nMission > Settings - Team 2\n"
                 "Mission > -\nMission > Third Side...\nMission > Time Limit...\nMission > Match Options...\n"
                 "Mission > -\nMission > Preview in Redux HD\n" +
                 help);
    CHECK_EQ(TextOf(menuBarOf(false, MapView::waitsForPick)),
             file +
                 "Mission > Objectives\nMission > Events...\nMission > Settings\nMission > -\n"
                 "Mission > Starting Force...\nMission > Shop...\n" +
                 help);

    for (const uint32_t command : {ID_FILE_MRU_FIRST, ID_FILE_MRU_FILE16, IDS_ASSIGN_A_SPECIFIC_HEIGHT,
                                   ID_UNIT_SETTINGS, ID_BUILDING_SETTINGS, ID_DROP_ZONE_SETTINGS})
    {
        CHECK(MapView::waitsForPick(command));
    }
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
    // The mission yard's own campaign has that file.
    CHECK(refusal("CampaignYard").contains("campaign"));

    for (const char* name : {"", "m0102", "two words", "a.b", "1st", "CampaignYard"})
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

    // A campaign's mission by its own file too, which isn't its ground's.
    const MapListing mission{
        .name = "m0101", .title = "Campaign 1-1: Liberate work camps", .room = "mis0101", .match = false};
    CHECK(std::string(mapSearchText(mission).GetString()).contains("mis0101"));
    CHECK(!mission.shown().contains("mis0101"));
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
    model.update([](size_t match) { return match == 0; });
    CHECK(model.found().front().isPicked);
    CHECK(model.showsChoices());
    model.search("nothing is called this");
    CHECK(model.found().empty());
    model.search("");
    CHECK(!model.isSearching());
}

namespace
{
#include "MapFeaturesTable.inc"

    /// <summary>How many <paramref name="tiles"/> there are, and the first and last one's name where they have some.</summary>
    std::string EndsOf(std::span<const MapFeaturesModel::Tile> tiles)
    {
        const auto nameOf = [](const MapFeaturesModel::Tile& tile)
        {
            CString name = tile.piece.name;
            name.Trim();
            return std::string(name.GetString());
        };

        if (tiles.empty() || nameOf(tiles.front()).empty())
        {
            return std::to_string(tiles.size());
        }

        return tiles.size() == 1
                   ? std::format("1, {}", nameOf(tiles.front()))
                   : std::format("{}, {} to {}", tiles.size(), nameOf(tiles.front()), nameOf(tiles.back()));
    }

    /// <summary>What every page of <paramref name="model"/> lists, as MapFeaturesTable.inc has it.</summary>
    std::string PagesOf(MapFeaturesModel& model)
    {
        std::string pages;

        for (int32_t page = 0; page < static_cast<int32_t>(PiecePage::Count); page++)
        {
            const auto shown = static_cast<PiecePage>(page);
            model.showPage(shown);
            pages += std::format("{}\n", pageName(shown).GetString());
            std::string choices;

            for (const auto* offered : {&model.sides(), &model.variants()})
            {
                for (const MapFeaturesModel::Choice& choice : *offered)
                {
                    choices += std::format("{}{}", choices.empty() ? "" : ", ", choice.label.GetString());
                }
            }

            pages += choices.empty() ? "" : std::format("  ({})\n", choices);

            // A page without kinds is one.
            for (size_t kind = 0; kind < (std::max)(model.kinds().size(), size_t{1}); kind++)
            {
                model.showPage(shown, static_cast<int32_t>(kind));
                const std::string name =
                    model.kinds().empty() ? "" : std::format("{}: ", model.kinds()[kind].name.GetString());
                pages += std::format("  {}{}\n", name, EndsOf(model.tiles()));
            }
        }

        return pages;
    }

    /// <summary>What <paramref name="model"/> finds for each of the table's searches.</summary>
    std::string MatchesOf(MapFeaturesModel& model)
    {
        std::string matches;

        for (const char* typed : {"turret", "mad cat", "wall", "elemental", "nothing is called this"})
        {
            model.search(typed);
            matches += std::format("\"{}\"\n", typed);

            for (const MapFeaturesModel::Group& group : model.groups())
            {
                matches += std::format("  {}: {}\n", group.heading,
                                       EndsOf(std::span(model.found()).subspan(group.first, group.count)));
            }
        }

        return matches;
    }
}

/// <summary>
/// Map Features' lists are Windows' pane's too: each page and search has the kinds, pictures, order and choices the pane's
/// own had, and a 'Mech's variant is J at first.
/// </summary>
TEST_CASE("Editor window: Map Features has the pages and matches of the editor before")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("map-features-table");

    for (const bool isCermak : {false, true})
    {
        useTileSet(isCermak);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.makeMap(!isCermak, NewMapSettings{.size = 0, .texture = 0, .water = 0, .forest = 0, .hill = 0})
                    .value_or(false));
        PickedPieces taker;
        MapFeaturesModel model(taker);
        taker.Model = &model;
        model.start(!isCermak);
        constexpr int32_t J = 2;
        CHECK_EQ(model.variant(), J);
        CHECK_EQ(PagesOf(model), std::string(isCermak ? CermakPages : PortArthurPages));

        if (!isCermak)
        {
            CHECK_EQ(MatchesOf(model), std::string(PortArthurMatches));
        }
    }

    useTileSet(false);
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
    using namespace MCEditorWindowRun;

    /// <summary>The cells a building is put on and moved to, and one more's, near the middle where the view starts.</summary>
    constexpr POINT Placed = {180, 180};
    constexpr POINT Moved = {189, 180};
    constexpr POINT Erased = {174, 186};

    /// <summary>A step of a tool, as the view has it end once the button is let go.</summary>
    template <typename Tool, typename Use> void UseTool(EditorMap& map, Tool tool, const Use& use)
    {
        tool.begin(map);
        CHECK(use(tool));
        const std::unique_ptr<EditorAction> undo(tool.end());
        CHECK(undo != nullptr);
    }
}

/// <summary>About has the build's own version, whole.</summary>
TEST_CASE_ISOLATED("Editor window: About shows the build's version")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-about");
    MakeOwnMap(game);
    RunWindow(game, std::format("menu Help > About Mission Editor\n"
                                "expect text #version {}\n"
                                "expect whole #version\n"
                                "key Enter\n",
                                MCTestVersion::Shown()));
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
/// The mark that the arrows move over the matches goes to the nearest picture of the next row, stays at the ends, and is
/// gone over the first row.
/// </summary>
TEST_CASE("Editor window: the arrows mark the nearest match of the next row")
{
    // Three in a row, one under them, then two under another heading.
    constexpr std::array<MarkedMatch::Place, 6> Places = {{{0, 0}, {72, 0}, {144, 0}, {0, 82}, {0, 199}, {72, 199}}};
    const auto placeOf = [&](size_t match) { return Places[match]; };
    MarkedMatch marked;
    const auto move = [&](bool isDown)
    {
        marked.moveRow(isDown, Places.size(), placeOf);
        return marked.index();
    };

    CHECK_EQ(marked.picked(), 0U);
    CHECK(!move(false).has_value());
    marked.moveNext(true, Places.size());
    CHECK(!marked.index().has_value());
    marked.moveRow(true, 0, placeOf);
    CHECK(!marked.index().has_value());

    CHECK(move(true) == 0U);
    marked.moveNext(false, Places.size());
    CHECK(marked.index() == 0U);
    marked.moveNext(true, Places.size());
    marked.moveNext(true, Places.size());
    CHECK_EQ(marked.picked(), 2U);
    CHECK(move(true) == 3U);
    marked.moveNext(true, Places.size());
    marked.moveNext(true, Places.size());
    marked.moveNext(true, Places.size());
    CHECK(marked.index() == 5U);
    CHECK(move(true) == 5U);
    CHECK(move(false) == 3U);
    CHECK(move(false) == 0U);
    CHECK(!move(false).has_value());
}

/// <summary>
/// Map Features' search plays from the keys as Windows' does and EDITOR.md says: the arrows and Page Down mark a match and
/// scroll to it, Enter picks it and gives the keys back to the map, and Esc empties the search.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a match of Map Features' search is marked and picked by the keys")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // More matches than show at once, each of another name.
    constexpr std::string_view Search = "tank";
    constexpr size_t FewestMatches = 20;
    const MCEditorTestGame game("window-search-keys");
    MakeOwnMap(game);
    std::vector<std::string> names;

    {
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
        PickedPieces taker;
        MapFeaturesModel model(taker);
        taker.Model = &model;
        model.start(true);
        model.search(CString(std::string(Search).c_str()));

        for (size_t match = 0; match < model.found().size(); match++)
        {
            names.emplace_back(model.found()[match].piece.name.GetString());
        }
    }

    REQUIRE(names.size() >= FewestMatches);
    const auto expectMarked = [](const std::string& name) { return std::format("expect tile marked {}\n", name); };
    std::string script = std::format("menu File > Open...\ntype {}\nkey Enter\nkey Cmd+Shift+F\nkey Down Arrow\n"
                                     "expect tile marked\ntype {}\nexpect tile marked\n",
                                     OwnMap, Search);
    script += "key Down Arrow\n" + expectMarked(names[0]) + "key Right Arrow\n" + expectMarked(names[1]) +
              "key Left Arrow\n" + expectMarked(names[0]) + "key Up Arrow\nexpect tile marked\n";

    // To the end by pages: the last match shows. Then a letter more takes the mark away.
    for (size_t page = 0; page < names.size(); page++)
    {
        script += "key PageDown\n";
    }

    for (size_t match = 0; match < names.size(); match++)
    {
        script += "key Right Arrow\n";
    }

    script +=
        expectMarked(names.back()) +
        "type s\nexpect tile marked\nkey Backspace\nexpect tile marked\n"
        "key Down Arrow\nkey Right Arrow\nkey Enter\n" +
        std::format("expect tile on {}\nexpect value #library-search {}\n", names[1], Search) +
        // The keys are the map's again: Esc puts the piece away and leaves the search, then empties it from the box.
        "key Esc\nexpect tile on\n" + std::format("expect value #library-search {}\n", Search) +
        // Without a mark Enter picks the first, and a second Enter doesn't put it back.
        "key Cmd+Shift+F\nkey Up Arrow\n" +
        std::format("key Up Arrow\nkey Enter\nexpect tile on {0}\nkey Cmd+Shift+F\nkey Enter\n"
                    "expect tile on {0}\n",
                    names[0]) +
        "key Cmd+Shift+F\nkey Esc\nexpect class #library-clear hidden\n";
    RunWindow(game, script);
}

/// <summary>Another map starts Map Features without the last one's search, and the arrows then have no match to go to.</summary>
TEST_CASE_ISOLATED("Editor window: a map opened ends Map Features' search")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-search-map");
    MakeOwnMap(game);
    const std::string open = std::format("menu File > Open...\ntype {}\nkey Enter\n", OwnMap);
    RunWindow(game, open + "key Cmd+Shift+F\ntype guard house\nkey Down Arrow\nexpect tile marked Guard House\n" +
                        open +
                        "expect class #library-clear hidden\nkey Cmd+Shift+F\nkey Right Arrow\nkey Down Arrow\n"
                        "key PageDown\nkey Up Arrow\nexpect tile marked\n"
                        // What's typed now is all there is in the field.
                        "type guard house\nkey Down Arrow\nexpect tile marked Guard House\n");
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

/// <summary>What a mission's boxes take and refuse, on every system (MissionSettingsEdit.h).</summary>
TEST_CASE("Editor window: a mission's settings take what their boxes can have, and say what they can't")
{
    MissionSettings before;
    before.playerForceLimit = 200;
    before.timeLimit = 750;
    SettingsEdit solo(before, false);
    SettingsEdit match(before, true);
    const auto said = [](std::optional<CString> why) { return std::string(why.value_or(CString()).GetString()); };

    CHECK(solo.has(SettingNumber::TimeLimit));
    CHECK(solo.hasTechnologyBase());
    CHECK(!match.has(SettingNumber::TimeLimit));
    CHECK(!match.has(SettingNumber::CameraDrones));
    CHECK(!match.hasTechnologyBase());
    CHECK_EQ(said(solo.take(SettingNumber::DropWeight, "1200")), "");
    CHECK_EQ(said(solo.take(SettingNumber::DropWeight, "1201")), "Enter an integer between 5 and 1200.");
    CHECK_EQ(said(match.take(SettingNumber::DropWeight, "1200")), "");
    CHECK_EQ(said(match.take(SettingNumber::DropWeight, "1201")), "Enter an integer between 5 and 1200.");
    CHECK_EQ(said(solo.take(SettingNumber::SensorProbes, "6")), "Enter an integer between 0 and 5.");
    CHECK_EQ(said(solo.take(SettingNumber::SensorProbes, "")), "Enter an integer.");
    CHECK_EQ(said(solo.take(SettingNumber::SensorProbes, "a")), "Enter an integer.");
    CHECK_EQ(said(solo.take(SettingNumber::SensorProbes, " 4 ")), "");
    CHECK_EQ(solo.settings().playerForceLimit, 1200L);
    CHECK_EQ(solo.settings().artillerySensor, 4L);

    // A limit's seconds, which the box doesn't show, stay with its minutes.
    CHECK_EQ(std::string(solo.text(SettingNumber::TimeLimit).GetString()), "12");
    CHECK_EQ(said(solo.take(SettingNumber::TimeLimit, "12")), "");
    CHECK_EQ(solo.settings().timeLimit, 750L);
    CHECK_EQ(said(solo.take(SettingNumber::TimeLimit, "2")),
             std::string(resourceText(IDS_THE_TIME_LIMIT_MUST).GetString()));
    CHECK_EQ(said(solo.take(SettingNumber::TimeLimit, "")), "Enter a positive integer.");
    // The original's own message has no sign; the others have the warning's.
    CHECK_EQ(refusalStyle(resourceText(IDS_THE_TIME_LIMIT_MUST)), static_cast<UINT>(MB_OK));
    CHECK_EQ(refusalStyle("Enter a positive integer."), static_cast<UINT>(MB_OK | MB_ICONEXCLAMATION));
    CHECK_EQ(solo.settings().timeLimit, 750L);
    CHECK_EQ(said(solo.take(SettingNumber::TimeLimit, "0")), "");
    CHECK_EQ(solo.settings().timeLimit, 0L);

    const std::vector<MCMapOptionValue> set = {{.Key = "Pilot", .Value = "regular"}, {.Key = "Srms", .Value = "off"}};
    std::vector<size_t> picked;

    for (const MatchOptionRow& row : matchOptionRows(set))
    {
        CHECK_EQ(std::string(row.choices.front().GetString()), "HOST'S CHOICE");
        picked.push_back(row.picked);
    }

    CHECK(matchOptionsPicked(picked) == set);
}

namespace
{
    /// <summary>
    /// <see cref="OwnMission"/> after the window's test has changed each of a match's boxes: the title and description are
    /// its boxes' texts.
    /// </summary>
    constexpr std::string_view ChangedMatch = R"({
  "format": 1,
  "kind": "match",
  "title": "Hold It",
  "description": "Hold the plant.\nThen the hill.",
  "time limit": 25,
  "teams": {
    "team 1": {
      "small artillery": 3, "large artillery": 2, "sensor probes": 1, "resource points": 5000, "drop weight": 400,
      "briefing": { "objectives": "Hold the plant.\nUntil dark.", "description": "It's \"ours\"." }
    },
    "team 2": { "small artillery": 5, "briefing": { "title": "Take It" } }
  },
  "third side": { "name": "Locals", "fights": "alongside team 2" },
  "match options": { "artillery": "on", "lrms": "off" },
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [160, 250] } },
  "objectives": {
    "team 1": [{ "do": "destroy buildings", "targets": ["plant"] }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>A solo mission of the map maker's, and what its boxes make of it.</summary>
    constexpr std::string_view OwnRaid = R"({
  "format": 1,
  "kind": "solo",
  "title": "Raid",
  "drop zones": [[100, 100], [103, 100], [106, 100]],
  "units": { "first": { "type": "Mad Cat A", "at": [120, 120], "side": "enemy" } },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
    constexpr std::string_view ChangedRaid = R"({
  "format": 1,
  "kind": "solo",
  "title": "Night Raid",
  "briefing": { "objectives": "Go in." },
  "time limit": 30,
  "technology base": "clan",
  "settings": { "camera drones": 2 },
  "force": {
    "units": [{ "type": "Commando A", "equipment": { "Laser": 1, "Machine Gun": 2, "Sensor - Basic": 0 } }, { "type": "Harasser", "number": 3 }],
    "pilots": ["HAWK"]
  },
  "shop": {
    "starts with": "inner sphere",
    "units": { "Bulldog": "none", "Harasser": 7 },
    "pilots": { "HAWK": "none" }
  },
  "drop zones": [[100, 100], [103, 100], [106, 100]],
  "units": { "first": { "type": "Mad Cat A", "at": [120, 120], "side": "enemy" } },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
}

/// <summary>
/// Each box of a match map's Mission menu, by the keys and the pointer: the files are those of a mission's text that says
/// the same. A number its box can't have is refused, and the box stays.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a match map's settings, briefing, third side, limit and options are saved")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    CheckSavedAs(
        OwnMission,
        "menu Mission > Description\n"
        "expect value #description The plant.\n"
        "key Cmd+A\n"
        "type Hold the plant.\n"
        "key Enter\n"
        "type Then the hill.\n"
        "click #ok\n"
        "menu Mission > Settings - Team 1\n"
        "expect text #title Settings - Team 1\n"
        "type 6\n"
        "answer ok\n"
        "key Enter\n"
        "expect message Enter an integer between 0 and 5.\n"
        "type 3\n"
        "key Tab\n"
        "type 2\n"
        "key Tab\n"
        "type 1\n"
        "key Tab\n"
        "type 5000\n"
        "key Tab\n"
        "type 400\n"
        "click #briefing\n"
        "type Hold It\n"
        "key Tab\n"
        "type Hold the plant.\n"
        "key Enter\n"
        "type Until dark.\n"
        "key Tab\n"
        "type It's \"ours\".\n"
        "click #ok\n"
        "click #ok\n"
        // A briefing's own OK keeps it, whatever becomes of the settings.
        "menu Mission > Settings - Team 2\n"
        "type 5\n"
        "key Enter\n"
        "menu Mission > Settings - Team 2\n"
        "expect value #small-artillery 5\n"
        "type 1\n"
        "click #briefing\n"
        "type Take It\n"
        "key Enter\n"
        "key Esc\n"
        "menu Mission > Third Side...\n"
        "expect value #side-name Renegades\n"
        "type Locals\n"
        "click \"Alongside Team 2\"\n"
        "key Enter\n"
        "menu Mission > Time Limit...\n"
        "type 2\n"
        "answer ok\n"
        "key Enter\n"
        "expect message more than 2 minutes\n"
        "type 2x5\n"
        "expect value #time-limit 25\n"
        "key Enter\n"
        "menu Mission > Match Options...\n"
        "key Down Arrow\n"
        "click #option-5\n"
        "key Down Arrow\n"
        "key Down Arrow\n"
        "key Enter\n"
        "click #ok\n",
        ChangedMatch,
        "message: Enter an integer between 0 and 5.\n"
        "message: The time limit must be more than 2 minutes. If you do not want a time limit, set it to 0.\n");
}

/// <summary>
/// Each box of a solo mission's Mission menu: its settings and briefing, its starting force with a unit's equipment, and
/// its shop. The force and the shop are undone and done again.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a solo mission's settings, starting force and shop are saved")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    CheckSavedAs(OwnRaid,
                 "menu Mission > Settings\n"
                 "expect text #title Settings\n"
                 "click #time-limit\n"
                 "key Cmd+A\n"
                 "type 30\n"
                 "click #camera-drones\n"
                 "key Cmd+A\n"
                 "type 2\n"
                 "click \"Clan\"\n"
                 "click #briefing\n"
                 "type Night Raid\n"
                 "click #objectives\n"
                 "type Go in.\n"
                 "click #ok\n"
                 "click #ok\n"
                 "expect menu off Edit > Undo\n"
                 "menu Mission > Starting Force...\n"
                 "expect text #units 0 of 50 units\n"
                 "type commando a\n"
                 "key Enter\n"
                 "expect class #equipment push\n"
                 "click #equipment\n"
                 "expect text #title Equipment - Commando A\n"
                 // All it comes with is taken off, its sensor too.
                 "click line #unit-parts\n"
                 "key Del\n"
                 "key Del\n"
                 "key Del\n"
                 "key Del\n"
                 "key Del\n"
                 "key Del\n"
                 "click #part-search\n"
                 "type laser\n"
                 "key Enter\n"
                 "key Cmd+A\n"
                 "type machine gun\n"
                 "key Enter\n"
                 "key Enter\n"
                 "click #ok\n"
                 "expect text #given Custom\n"
                 "click #thing-search\n"
                 "key Cmd+A\n"
                 "type harasser\n"
                 "click #thing-add\n"
                 "click #number\n"
                 "key Cmd+A\n"
                 "type 3\n"
                 "expect text #units 4 of 50 units\n"
                 "click #thing-search\n"
                 "key Cmd+A\n"
                 "type hawk\n"
                 "key Enter\n"
                 "click #ok\n"
                 "expect menu on Edit > Undo\n"
                 "key Cmd+Z\n"
                 "expect menu off Edit > Undo\n"
                 "key Cmd+Y\n"
                 "menu Mission > Shop...\n"
                 "expect value #shop-start 1\n"
                 "click #shop-start\n"
                 "key Up Arrow\n"
                 "key Enter\n"
                 "expect value #shop-start 0\n"
                 "click #thing-search\n"
                 "type bulldog\n"
                 "click #for-sale-0\n"
                 "click #thing-search\n"
                 "key Cmd+A\n"
                 "type harasser\n"
                 "click #for-sale-2\n"
                 "type 7\n"
                 "click #thing-search\n"
                 "key Cmd+A\n"
                 "type hawk\n"
                 "expect class #for-sale-1 off\n"
                 "click #for-sale-0\n"
                 "click #ok\n",
                 ChangedRaid);
}

#ifdef __APPLE__
/// <summary>
/// A match map's description is saved with a line's end where its box breaks a line, as Windows' does: the room of 1998
/// shows its lines as they're written. The line is one of 1998's own, which its box has room for. The Mac alone: the lines
/// are as long as Arial Narrow makes them.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a match map's description is saved with its box's lines")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Before = R"("description": "The plant.")";
    std::string wrapped(OwnMission);
    wrapped.replace(
        wrapped.find(Before), Before.size(),
        R"("description": "There are 6 bases. To win the mission, you must capture \nthem all.\n\nOr not.")");
    CheckSavedAs(OwnMission,
                 "menu Mission > Description\n"
                 "key Cmd+A\n"
                 "type There are 6 bases. To win the mission, you must capture them all.\n"
                 "key Enter\n"
                 "key Enter\n"
                 "type Or not.\n"
                 "click #ok\n"
                 // What was broken is one line again for the box to break.
                 "menu Mission > Description\n"
                 "expect value #description you must capture them all.\n"
                 "click #ok\n",
                 wrapped);
}
#endif

/// <summary>A box left with Cancel or Escape changes nothing, whatever was done in it.</summary>
TEST_CASE_ISOLATED("Editor window: a mission's boxes change nothing when they're cancelled")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    CheckSavedAs(OwnMission,
                 "menu Mission > Description\n"
                 "type More.\n"
                 "click #cancel\n"
                 "menu Mission > Settings - Team 1\n"
                 "type 3\n"
                 "click #briefing\n"
                 "type Other\n"
                 "key Esc\n"
                 "key Esc\n"
                 "menu Mission > Third Side...\n"
                 "type Locals\n"
                 "click \"Alongside Team 1\"\n"
                 "key Esc\n"
                 "menu Mission > Time Limit...\n"
                 "type 25\n"
                 "key Esc\n"
                 "menu Mission > Match Options...\n"
                 "key Down Arrow\n"
                 "click #cancel\n"
                 "expect menu off Edit > Undo\n",
                 OwnMission);
    CheckSavedAs(OwnRaid,
                 "menu Mission > Settings\n"
                 "type 3\n"
                 "click \"Clan\"\n"
                 "key Esc\n"
                 "menu Mission > Starting Force...\n"
                 "type commando a\n"
                 "key Enter\n"
                 "click #cancel\n"
                 "menu Mission > Shop...\n"
                 "type bulldog\n"
                 "click #for-sale-0\n"
                 "click #cancel\n"
                 "expect menu off Edit > Undo\n",
                 OwnRaid);
}

#endif
