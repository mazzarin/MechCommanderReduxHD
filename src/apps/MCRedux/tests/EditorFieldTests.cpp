// Port-only (Redux HD): the values of an order or objective as a box's fields change them (ParameterEdit.h), the picks
// on the map for them (MapPickTool.h), and the fields and picks in the window of the systems without MFC
// (window/BoxFields.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorText.h"
#include "../../MCEditor/MapPickTool.h"
#include "../../MCEditor/ParameterEdit.h"
#include "../../MCEditor/PlaceObjectTool.h"
#include "../../MCEditor/window/BoxFields.h"
#include "../../MCEditor/window/MainWindow.h"

#include <format>
#include <memory>
#include <string>
#include <vector>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>A building and a unit near the middle, where the view starts, and cells with nothing on them.</summary>
    constexpr std::string_view Mission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The plant.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [180, 180] } },
  "units": { "car": { "type": "Sedan", "at": [192, 180], "side": "team 2", "orders": { "do": "none" } } },
  "objectives": { "team 1": [{ "do": "destroy all enemies" }], "team 2": [{ "do": "destroy all enemies" }] }
}
)";

    constexpr POINT Plant = {180, 180};
    constexpr POINT Car = {192, 180};
    constexpr POINT Free = {186, 189};
    constexpr POINT FreeToo = {174, 186};

    /// <summary>What a pick tells of, in order.</summary>
    struct Heard
    {
        std::vector<std::string> prompts;
        std::vector<MapPick> picks;
        int32_t left = 0;
    };

    class Listener final : public MapPickAsker
    {
    public:
        explicit Listener(Heard& heard) : _heard(heard) {}
        void showPrompt(const char* prompt) override { _heard.prompts.emplace_back(prompt); }
        void picked(const MapPick& pick) override { _heard.picks.push_back(pick); }
        void left() override { _heard.left++; }

    private:
        Heard& _heard;
    };

    /// <summary>Clicks with <paramref name="tool"/> on a cell as the view does; false where it can't pick.</summary>
    bool Click(MapPickTool& tool, EditorMap& map, const POINT& cell)
    {
        const POINT at = PlaceObjectTool::cellCentreView(map, cell.x, cell.y);
        tool.begin(map);

        if (!tool.canApply(map, at.x, at.y, 0))
        {
            return false;
        }

        tool.apply(map, at.x, at.y, 0);
        tool.end();
        return true;
    }

    std::string PointsOf(const std::vector<POINT>& points)
    {
        std::string text;

        for (const POINT& point : points)
        {
            text += std::format("({}, {})", point.x, point.y);
        }

        return text;
    }

    /// <summary>The middle of a cell, as a path's or an area's place has it.</summary>
    POINT PlaceOf(EditorMap& map, const POINT& cell)
    {
        int32_t x = 0;
        int32_t y = 0;
        map.cellToWorld(cell.x, cell.y, &x, &y);
        return {x, y};
    }
}

/// <summary>A number copied with a space before it is read too.</summary>
TEST_CASE("Editor fields: a typed number is read as Windows reads one")
{
    constexpr int32_t Most = 1000;
    CHECK_EQ(typedNumber("50", Most), 50);
    CHECK_EQ(typedNumber(" \t50 ", Most), 50);
    CHECK_EQ(typedNumber("4x", Most), 4);
    CHECK_EQ(typedNumber("1001", Most), Most);
    CHECK_EQ(typedNumber("3000000000", Most), Most);
    // Windows' own says 0.
    CHECK_EQ(typedNumber("99999999999", Most), Most);

    for (const char* const none : {"", "  ", "x4", "-5"})
    {
        CHECK_EQ(typedNumber(none, Most), 0);
    }
}

/// <summary>
/// A pick says what to click, takes only what its filter does, and tells who asked once; a path's points go one by one, and
/// a pick given up or left has none.
/// </summary>
TEST_CASE("Editor fields: a pick on the map tells the box that asked, and no other")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("field-picks");
    MakeOwnMap(game, Mission);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
    EditorMap& map = *document.map;
    constexpr int32_t FilterShift = 16;
    Heard heard;

    {
        MapPickTool tool(PICK_UNIT_OR_STRUCTURE | PICK_NOT_ENEMYS << FilterShift, std::make_unique<Listener>(heard));
        CHECK(!Click(tool, map, Free));
        CHECK(!Click(tool, map, Car));
        CHECK(heard.picks.empty());
        CHECK(Click(tool, map, Plant));
    }

    REQUIRE_EQ(heard.picks.size(), size_t{1});
    CHECK(!heard.picks[0].isNothing());
    CHECK_EQ(heard.picks[0].point.x, Plant.x);
    CHECK_EQ(heard.picks[0].objectId, map.objectAtCell(Plant.x, Plant.y)->id);
    CHECK_EQ(heard.left, 0);
    REQUIRE_EQ(heard.prompts.size(), size_t{2});
    CHECK(heard.prompts[0].contains("a unit or a building"));
    CHECK_EQ(heard.prompts[1], std::string());

    heard = {};

    {
        MapPickTool tool(PICK_PATH, std::make_unique<Listener>(heard));
        CHECK(Click(tool, map, Free));
        CHECK(Click(tool, map, FreeToo));
        CHECK(Click(tool, map, Free));
        CHECK(!Click(tool, map, Car));
        tool.removeLastPoint(map);
        CHECK(heard.picks.empty());
        tool.finish(map);
    }

    REQUIRE_EQ(heard.picks.size(), size_t{1});
    CHECK(heard.picks[0].isPath);
    CHECK_EQ(PointsOf(heard.picks[0].path), PointsOf({PlaceOf(map, Free), PlaceOf(map, FreeToo)}));

    heard = {};

    {
        MapPickTool tool(PICK_PATH, std::make_unique<Listener>(heard));
        CHECK(Click(tool, map, Free));
        tool.giveUp(map);
    }

    REQUIRE_EQ(heard.picks.size(), size_t{1});
    CHECK(heard.picks[0].isNothing());
    CHECK_EQ(heard.left, 0);
    std::make_unique<MapPickTool>(PICK_LOCATION, std::make_unique<Listener>(heard)).reset();
    CHECK_EQ(heard.picks.size(), size_t{1});
    CHECK_EQ(heard.left, 1);
}

/// <summary>
/// A value is as it was until it's saved; a pick given up and an empty number leave it; a target whose object is gone, or
/// that a right click cleared, is unset.
/// </summary>
TEST_CASE("Editor fields: a value takes what its field has as it's saved, and not before")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("field-values");
    MakeOwnMap(game, Mission);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
    EditorMap& map = *document.map;
    const uint32_t car = map.objectAtCell(Car.x, Car.y)->id;

    TargetParameter target(PARAMETER_UNIT, true);
    TargetEdit edit(target, 0, true);
    CHECK(edit.text().IsEmpty());
    CHECK_EQ(edit.pickMode(), static_cast<int32_t>(PICK_UNIT_OR_STRUCTURE));
    edit.setPicked({.objectId = car, .point = Car});
    CHECK_EQ(std::string(edit.text().GetString()), std::string("Sedan"));
    CHECK(!target.isSet());
    edit.setPicked({});
    CHECK(edit.save(map));
    CHECK_EQ(target.objectId, static_cast<int32_t>(car));
    CHECK_EQ(target.cellCol, static_cast<int32_t>(Car.x));
    // Either kind was offered, and it's a unit.
    CHECK(!target.structure);

    TargetEdit gone(target, 0);
    gone.setPicked({.objectId = car, .point = Free});
    CHECK(gone.save(map));
    CHECK(!target.isSet());
    TargetEdit cleared(target, 0);
    cleared.setPicked({.objectId = car, .point = Car});
    cleared.clear();
    CHECK(cleared.text().IsEmpty());
    CHECK(cleared.save(map));
    CHECK(!target.isSet());

    AreaParameter area;
    AreaEdit centre(area);
    CHECK(!centre.save(map));
    centre.setPicked({.point = {-300, 40}});
    CHECK_EQ(std::string(centre.text().GetString()), std::string("(-300, 40)"));
    CHECK(centre.save(map));
    CHECK_EQ(area.x, -300);

    PathParameter path;
    PathEdit points(path);
    points.setPicked({.isPath = true, .path = {{1, 2}, {-3, 4}}});
    points.setPicked({.isPath = true});
    CHECK_EQ(std::string(points.text().GetString()), std::string("(1, 2)(-3, 4)"));
    CHECK(points.save(map));
    CHECK(path.points.size() == 2 && path.points.back().x == -3);

    NumberParameter number(7);
    NumberEdit typed(number);
    CHECK_EQ(std::string(typed.text().GetString()), std::string("7"));
    typed.setText("");
    CHECK(typed.save(map));
    CHECK_EQ(number.value, 7L);
    typed.setText("All");
    CHECK(typed.save(map));
    CHECK_EQ(number.value, PARAMETER_ALL);

    // 1998's escorts are a few degrees off their direction.
    constexpr long NearlyAhead = 3;
    DirectionParameter direction;
    direction.value = NearlyAhead;
    DirectionEdit way(direction);
    CHECK_EQ(way.choices().size(), size_t{8});
    CHECK(way.save(map));
    CHECK_EQ(direction.value, NearlyAhead);
    way.choose(2);
    CHECK(way.save(map));
    CHECK_EQ(DirectionEdit(direction).chosen(), 2);
}

namespace
{
    /// <summary>A box with a field of each kind, in the order their ids are here.</summary>
    class ValuesBox final : public FieldsBox
    {
    public:
        explicit ValuesBox(WindowBoxHost& host) : FieldsBox("Values"), _host(host)
        {
            Target.name = "Target";
            Area.name = "Area";
            Path.name = "Path";
            Number.name = "Number";
            Check.name = "Check";
            Way.name = "Way";

            for (Parameter* parameter : std::initializer_list<Parameter*>{&Target, &Area, &Path, &Number, &Check, &Way})
            {
                _edits.push_back(ParameterEdit::make(*parameter, 0));
            }
        }

        void Save(EditorMap& map)
        {
            for (const std::unique_ptr<ParameterEdit>& edit : _edits)
            {
                CHECK(edit->save(map));
            }
        }

        TargetParameter Target{PARAMETER_STRUCTURE, true};
        AreaParameter Area;
        PathParameter Path;
        NumberParameter Number{5};
        BoolParameter Check;
        DirectionParameter Way;
        int32_t Changes = 0;

    protected:
        void change(const BoxFieldChange& change) override
        {
            Changes++;
            const auto at = std::ranges::find(Ids, change.id) - std::begin(Ids);
            changeValue(*_edits[static_cast<size_t>(at)], change, _host);
        }

        std::vector<BoxField> fields() const override
        {
            std::vector<BoxField> fields;

            for (size_t i = 0; i < _edits.size(); i++)
            {
                fields.push_back(boxFieldOf(*_edits[i], std::string(Ids[i])));
            }

            fields.back().isEnabled = Changes > 0;
            return fields;
        }

    private:
        static constexpr std::string_view Ids[] = {"target", "area", "path", "number", "check", "way"};

        WindowBoxHost& _host;
        std::vector<std::unique_ptr<ParameterEdit>> _edits;
    };
}

/// <summary>
/// A box's fields are typed, ticked and chosen in, and picked for on the map, for which the box steps aside: it comes back
/// with the pick, and as it was from one given up or left for another tool.
/// </summary>
TEST_CASE_ISOLATED("Editor fields: a box steps aside while a value of its is picked on the map")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("field-box");
    MakeOwnMap(game, Mission);
    bool isAccepted = false;
    const auto openBox = [&](MainWindow& window)
    {
        REQUIRE(window.mapDocument().openMission(CString(std::string(OwnMap).c_str()), true));
        EditorMap& map = *window.mapDocument().map;
        map.objectAtCell(Car.x, Car.y)->selected = true;
        ValuesBox box(window.boxHost());
        isAccepted = window.boxHost().runBox(box);
        box.Save(map);
        CHECK_EQ(box.Target.objectId, static_cast<int32_t>(map.objectAtCell(Plant.x, Plant.y)->id));
        CHECK_EQ(box.Area.x, static_cast<int32_t>(PlaceOf(map, Free).x));
        CHECK_EQ(box.Path.points.size(), size_t{2});
        CHECK_EQ(box.Number.value, 42L);
        CHECK(box.Check.value);
        CHECK_EQ(DirectionEdit(box.Way).chosen(), 2);
        // What was selected before the picks is again.
        CHECK(map.objectAtCell(Car.x, Car.y)->selected);
        CHECK(!map.objectAtCell(Plant.x, Plant.y)->selected);
        CHECK_EQ(window.statusText(), std::string());
    };

    RunWindow(game,
              std::format("expect text #caption Values\n"
                          "expect class #way-box off\n"
                          "expect menu off File > Save...\n"
                          "click #target-box\n"
                          "expect status Click a building. Escape goes back.\n"
                          "expect menu off File > Save...\n"
                          "expect menu off File > Exit\n"
                          "expect menu on Tools > Erase\n"
                          "click cell {2},{3}\n"
                          "expect status Click a building\n"
                          "click cell {0},{1}\n"
                          "expect text #target Processing Plant\n"
                          "click #target right\n"
                          "click #target-box\n"
                          "key Esc\n"
                          "click #target-box\n"
                          "click cell {0},{1}\n"
                          "click #area-box\n"
                          "click cell {2},{3}\n"
                          "click #path-box\n"
                          "click cell {2},{3}\n"
                          "click cell {4},{5}\n"
                          "click cell {2},{3}\n"
                          "key Backspace\n"
                          "key Enter\n"
                          "expect text #path )(\n"
                          "click #number-box\n"
                          "expect value #number-box 5\n"
                          "key Cmd+A\n"
                          "type 4x2\n"
                          "expect value #number-box 42\n"
                          "click #check-box\n"
                          "expect class #check-box on\n"
                          "choose #way-box Right\n"
                          "click \"OK\"\n",
                          Plant.x, Plant.y, Free.x, Free.y, FreeToo.x, FreeToo.y),
              {}, openBox);
    CHECK(isAccepted);

    const auto leaveBox = [&](MainWindow& window)
    {
        REQUIRE(window.mapDocument().openMission(CString(std::string(OwnMap).c_str()), true));
        ValuesBox box(window.boxHost());
        isAccepted = window.boxHost().runBox(box);
        CHECK(!box.Target.isSet());
    };

    RunWindow(game,
              "click #target-box\n"
              "menu Tools > Rotate\n"
              "expect text #caption Values\n"
              "click \"Cancel\"\n"
              "expect menu checked Tools > Rotate\n",
              {}, leaveBox);
    CHECK(!isAccepted);
}

/// <summary>While a value is picked its prompt is whole in a small window too: the pointer's place gives way to it.</summary>
TEST_CASE_ISOLATED("Editor fields: a pick's prompt is whole in a small window")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("field-prompt");
    MakeOwnMap(game, Mission);
    const auto openBox = [](MainWindow& window)
    {
        REQUIRE(window.mapDocument().openMission(CString(std::string(OwnMap).c_str()), true));
        ValuesBox box(window.boxHost());
        window.boxHost().runBox(box);
    };

    const std::string said = SaidBy(game,
                                    std::format("click #path-box\n"
                                                "move cell {},{}\n"
                                                "expect status Click each point. Enter ends the path, Backspace\n"
                                                "expect whole #status-text\n"
                                                "key Esc\n"
                                                "key Esc\n",
                                                Plant.x, Plant.y),
                                    {.size = std::pair(700, 600), .whenOpen = openBox});
    CHECK_EQ(said, std::string());
}

#endif
