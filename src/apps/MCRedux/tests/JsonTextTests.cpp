#include "stdafx.h"
#include "MCTest.h"

#include "lib/MCJsonText.h"

#include <format>
#include <functional>
#include <random>

namespace
{
    MCOrderedJson Json(std::string_view text)
    {
        return MCOrderedJson::parse(text);
    }

    /// <summary>The first mistake of <paramref name="text"/>, as "line:column what".</summary>
    std::string MistakeOf(std::string_view text)
    {
        const auto read = MCJsonText::Read(text);
        return read.has_value()
                   ? ""
                   : std::format("{}:{} {}", read.error().At.Line, read.error().At.Column, read.error().What);
    }

    /// <summary><paramref name="text"/> after <paramref name="change"/> to what it says.</summary>
    std::string After(std::string_view text, const std::function<void(MCOrderedJson&)>& change)
    {
        const auto read = MCJsonText::Read(text);
        REQUIRE(read.has_value());
        MCOrderedJson value = read->Value;
        change(value);
        const std::string changed = MCJsonText::Changed(text, read->Value, value);
        const auto again = MCJsonText::Read(changed);

        // What it says is the change, whatever it looks like.
        if (!again.has_value() || MCOrderedJson(again->Value).get<nlohmann::json>() != value.get<nlohmann::json>())
        {
            FAIL(std::format("a changed text doesn't say what it was changed to:\n{}", changed));
        }

        return changed;
    }

    constexpr std::string_view Mission = R"({
  // The mission, by hand.
  "title": "Pad",   // shown in the list
  "units": {
    /* The guards */
    "guard 1": { "at": [10, 20], "side": "third side" }, // on the wall
    "guard 2": { "at": [12, 20], "side": "third side" },

    // Comes late.
    "wave": { "at": [30, 40], "comes in at": "3:00" }
  },
  "zones": [[1, 2], [3, 4], [5, 6]]
}
)";
}

TEST_CASE("a mission's text is read with its comments, and each value knows its place")
{
    const auto read = MCJsonText::Read(Mission);
    REQUIRE(read.has_value());
    CHECK_EQ(read->Value["units"]["guard 2"]["at"][0].get<int>(), 12);
    const auto wave = read->Find("units")->get().Find("wave");
    REQUIRE(wave.has_value());
    CHECK((MCJsonText::PlaceOf(Mission, wave->get().KeyStart) == MCTextPlace{.Line = 10, .Column = 5}));
    CHECK(!read->Find("nothing").has_value());
    // A comma after the last, a byte order mark and Windows' line ends are read too.
    CHECK(MCJsonText::Read("\xEF\xBB\xBF{\r\n \"a\": [1, 2,],\r\n}\r\n").has_value());
    // At a line's start, at its end, and at the text's.
    CHECK((MCJsonText::PlaceOf("a\nbc\n", 1) == MCTextPlace{.Line = 1, .Column = 2}));
    CHECK((MCJsonText::PlaceOf("a\nbc\n", 2) == MCTextPlace{.Line = 2, .Column = 1}));
    CHECK((MCJsonText::PlaceOf("a\nbc\n", 5) == MCTextPlace{.Line = 3, .Column = 1}));
    // A column counts letters, not bytes.
    CHECK((MCJsonText::PlaceOf("\"\xC3\xA9\" x", 5) == MCTextPlace{.Line = 1, .Column = 5}));

    // Every place of a text on one line, as many programs write it, and of one with lines, by the letters gone by.
    for (const std::string_view text :
         {"{\"\xC3\xA9t\xC3\xA9\":[1,\"\xE2\x82\xAC\"],\"b\":2}", "\xC3\xA9\n\n\xE2\x82\xAC \xC3\xA9\r\nb\n"})
    {
        const MCTextPlaces places(text);
        MCTextPlace expected;

        for (size_t at = 0; at <= text.size(); at++)
        {
            CHECK((places.Of(at) == expected));

            if (at < text.size() && text[at] == '\n')
            {
                expected = {.Line = expected.Line + 1, .Column = 1};
            }
            else if (at < text.size() && (static_cast<uint8_t>(text[at]) & 0xc0) != 0x80)
            {
                expected.Column++;
            }
        }

        // One past the text is its end.
        CHECK((places.Of(text.size() + 1) == expected));
    }
}

TEST_CASE("a mission's text with a mistake says what and where")
{
    CHECK_EQ(MistakeOf("{\n  \"a\": 1\n  \"b\": 2\n}"), "2:9 a comma or a } is missing before '\"'");
    CHECK_EQ(MistakeOf("{ \"a\": 1, \"a\": 2 }"), "1:11 \"a\" is given twice");
    CHECK_EQ(MistakeOf("{ \"a\": yes }"), "1:8 yes is neither a number, true nor false (put \" around a text)");
    CHECK_EQ(MistakeOf("{ \"a\": \"open }"), "1:8 this text has no \" to end it");
    CHECK_EQ(MistakeOf("{ \"a\": [1, 2 "), "1:8 this [ has no ] to close it");
    CHECK_EQ(MistakeOf("{ a: 1 }"), "1:3 a name in \" is missing before 'a'");
    CHECK_EQ(MistakeOf("{ \"a\" 1 }"), "1:7 a : is missing after \"a\"");
    CHECK_EQ(MistakeOf("{ \"a\": , }"), "1:8 a value is missing before ','");
    CHECK_EQ(MistakeOf("{} {}"), "1:4 '{' after the end of the file's last value");
    CHECK_EQ(MistakeOf("/* open"), "1:1 this comment has no */ to end it");
    CHECK_EQ(MistakeOf("{ \"a\": \"C:\\maps\" }"),
             "1:8 this text holds a \\ or a letter JSON can't read (write \\ as \\\\)");
    CHECK_EQ(MistakeOf(std::string(1000, '[')), "1:33 too many values inside each other");
    // The library ends a number at a zero byte, and would read this one as 1.
    CHECK(MistakeOf(std::string_view("{ \"a\": 1\0009 }", 12)).starts_with("1:8 "));
    CHECK_EQ(MistakeOf(""), "1:1 a value is missing at the end of the file");
}

TEST_CASE("a value changed in a mission's text changes that value alone")
{
    std::string wanted(Mission);
    wanted.replace(wanted.find("[12, 20]"), 8, "[12, 25]");
    CHECK_EQ(After(Mission, [](MCOrderedJson& value) { value["units"]["guard 2"]["at"][1] = 25; }), wanted);
    CHECK_EQ(After(Mission, [](MCOrderedJson&) {}), std::string(Mission));

    // Windows' line ends stay Windows'.
    const std::string windows =
        After("{\r\n  \"a\": 1, // one\r\n  \"b\": 2\r\n}\r\n", [](MCOrderedJson& value) { value["c"] = 3; });
    CHECK_EQ(windows, "{\r\n  \"a\": 1, // one\r\n  \"b\": 2,\r\n  \"c\": 3\r\n}\r\n");
    // One line of theirs in another text isn't the text's.
    CHECK_EQ(After("{\n  \"a\": 1,\r\n  \"b\": 2\n}\n", [](MCOrderedJson& value) { value["b"] = 3; }),
             "{\n  \"a\": 1,\n  \"b\": 3\n}\n");
}

TEST_CASE("a thing taken out of a mission's text goes with its comments, and a new one is set out as its neighbours")
{
    std::string wanted(Mission);
    const size_t guard = wanted.find("\n    /* The guards */");
    wanted.erase(guard, wanted.find("\n    \"guard 2\"") - guard);
    CHECK_EQ(After(Mission, [](MCOrderedJson& value) { value["units"].erase("guard 1"); }), wanted);

    // The last one, whose comma goes from the one before.
    wanted = Mission;
    const size_t wave = wanted.find(",\n\n    // Comes late.");
    wanted.erase(wave, wanted.find("\n  },") - wave);
    CHECK_EQ(After(Mission, [](MCOrderedJson& value) { value["units"].erase("wave"); }), wanted);

    wanted = Mission;
    wanted.insert(wanted.find("\n  },"), ",\n    \"scout\": { \"at\": [7, 8] }");
    CHECK_EQ(After(Mission, [](MCOrderedJson& value) { value["units"]["scout"] = Json(R"({"at": [7, 8]})"); }), wanted);

    // A list keeps what's still in it, a value added or taken out anywhere.
    const std::string zones =
        After(Mission, [](MCOrderedJson& value) { value["zones"] = Json("[[3, 4], [9, 9], [5, 6]]"); });
    CHECK(zones.contains("\"zones\": [[3, 4], [9, 9], [5, 6]]\n"));
    const std::string none = After(Mission, [](MCOrderedJson& value) { value["zones"] = Json("[]"); });
    CHECK(none.contains("\"zones\": []\n"));
    CHECK_EQ(After("{ \"a\": [] }", [](MCOrderedJson& value) { value["a"] = Json("[[1, 2]]"); }),
             "{ \"a\": [[1, 2]] }");
}

TEST_CASE("a thing that becomes one of a list keeps its comments, and so does the one a list is left with")
{
    // A unit's order, and a second one after it.
    constexpr std::string_view One = R"({
  "units": {
    "tank": {
      "orders": { /* from the west */ "do": "go to", "path": [[150, 150]] }, // slowly
      "at": [1, 2]
    }
  }
}
)";
    constexpr std::string_view Two = R"({
  "units": {
    "tank": {
      "orders": [
        { /* from the west */ "do": "go to", "path": [[150, 150]] },
        { "do": "attack" }
      ], // slowly
      "at": [1, 2]
    }
  }
}
)";
    const auto orders = [](MCOrderedJson& value) -> MCOrderedJson& { return value["units"]["tank"]["orders"]; };
    CHECK_EQ(After(One, [&](MCOrderedJson& value)
                   { orders(value) = MCOrderedJson::array({orders(value), Json(R"({"do": "attack"})")}); }),
             std::string(Two));
    CHECK_EQ(After(Two, [&](MCOrderedJson& value) { orders(value) = MCOrderedJson(orders(value)[0]); }),
             std::string(One));

    // Set out over lines, with a new one before it; and changed, with one after it.
    constexpr std::string_view Lines = R"({
  "do": {
    // The way out
    "say": "Go"
  }
}
)";
    CHECK_EQ(After(Lines, [](MCOrderedJson& value) { value["do"] = Json(R"([{"wait": "0:30"}, {"say": "Go"}])"); }),
             R"({
  "do": [
    { "wait": "0:30" },
    {
      // The way out
      "say": "Go"
    }
  ]
}
)");
    CHECK_EQ(After(Lines, [](MCOrderedJson& value) { value["do"] = Json(R"([{"say": "Stay"}, {"wait": "0:30"}])"); }),
             R"({
  "do": [
    {
      // The way out
      "say": "Stay"
    },
    { "wait": "0:30" }
  ]
}
)");

    // A list of one in the text, of which the values say the one thing alone: it stays a list.
    const std::string_view listed = R"({ "orders": [ /* first */ { "do": "go to" } ] })";
    const MCOrderedJson before = Json(R"({"orders": {"do": "go to"}})");
    CHECK_EQ(MCJsonText::Changed(listed, before, Json(R"({"orders": {"do": "sentry"}})")),
             R"({ "orders": [ /* first */ { "do": "sentry" } ] })");
    CHECK_EQ(MCJsonText::Changed(listed, before, Json(R"({"orders": [{"do": "go to"}, {"do": "attack"}]})")),
             R"({ "orders": [ /* first */ { "do": "go to" }, { "do": "attack" } ] })");
}

TEST_CASE("a value a mission's text spells out though it needn't stays")
{
    // "facing" is the starting value: what the text says leaves it out, before and after.
    constexpr std::string_view Text = R"({ "at": [1, 2], "facing": "south" /* the gate */ })";
    CHECK_EQ(MCJsonText::Changed(Text, Json(R"({"at": [1, 2]})"), Json(R"({"at": [1, 3]})")),
             R"({ "at": [1, 3], "facing": "south" /* the gate */ })");
    // Turned away from it, it's written; turned back, it goes.
    CHECK_EQ(MCJsonText::Changed(Text, Json(R"({"at": [1, 2]})"), Json(R"({"at": [1, 2], "facing": "north"})")),
             R"({ "at": [1, 2], "facing": "north" /* the gate */ })");
    CHECK_EQ(MCJsonText::Changed(R"({ "at": [1, 2], "facing": "north" })", Json(R"({"at": [1, 2], "facing": "north"})"),
                                 Json(R"({"at": [1, 2]})")),
             R"({ "at": [1, 2] })");
}

TEST_CASE("a member whose name the text writes in other capitals than the values do is that member")
{
    constexpr std::string_view Text = R"({ "Sensors": "off", /* dark */ "mines": "off" })";
    const MCOrderedJson before = Json(R"({"sensors": "off", "mines": "off"})");
    CHECK_EQ(MCJsonText::Changed(Text, before, Json(R"({"mines": "off"})")), R"({ "mines": "off" })");
    CHECK_EQ(MCJsonText::Changed(Text, before, Json(R"({"sensors": "on", "mines": "off"})")),
             R"({ "Sensors": "on", /* dark */ "mines": "off" })");
    // Two names the values tell apart are two members.
    CHECK_EQ(MCJsonText::Changed(R"({ "Guard": 1, "guard": 2 })", Json(R"({"Guard": 1, "guard": 2})"),
                                 Json(R"({"guard": 2})")),
             R"({ "guard": 2 })");
}

TEST_CASE("things whose order counts are written in their new order, each with its comments")
{
    constexpr std::string_view Text = R"({
  "events": {
    // The first wave.
    "wave": { "after": 60 }, // from the north
    "alarm": { "after": 90 },

    /* At last */
    "end": { "after": 120 }
  },
  "units": { "a": 1, "b": 2 }
}
)";
    const MCOrderedJson before = MCJsonText::Read(Text)->Value;
    MCOrderedJson after = before;
    after["events"] =
        Json(R"({"end": {"after": 120}, "alarm": {"after": 95}, "new": {"after": 5}, "wave": {"after": 60}})");
    after["units"] = Json(R"({"b": 2, "a": 1})");
    CHECK_EQ(MCJsonText::Changed(Text, before, after, {.Ordered = "events"}), R"({
  "events": {

    /* At last */
    "end": { "after": 120 },
    "alarm": { "after": 95 },
    "new": { "after": 5 },
    // The first wave.
    "wave": { "after": 60 } // from the north
  },
  "units": { "a": 1, "b": 2 }
}
)");
    // Moved alone, on one line, and with Windows' line ends.
    after = before;
    after["events"] = Json(R"({"alarm": {"after": 90}, "wave": {"after": 60}, "end": {"after": 120}})");
    const auto moved = MCJsonText::Read(MCJsonText::Changed(Text, before, after, {.Ordered = "events"}));
    REQUIRE(moved.has_value());
    CHECK_EQ(moved->Value["events"].dump(), after["events"].dump());
    const MCOrderedJson line = Json(R"({"events": {"a": 1, "b": 2, "c": 3}})");
    const MCOrderedJson turned = Json(R"({"events": {"c": 3, "a": 1, "b": 2}})");
    CHECK_EQ(MCJsonText::Changed("{\r\n\"events\": {\"a\": 1, \"b\": 2, \"c\": 3}\r\n}", line, turned,
                                 {.Ordered = "events"}),
             "{\r\n\"events\": {\"c\": 3, \"a\": 1, \"b\": 2}\r\n}");
    // Where the order says nothing, a text's own stays.
    CHECK_EQ(MCJsonText::Changed(Text, before, after), std::string(Text));
}

TEST_CASE("a value moved in its list takes its comments along")
{
    constexpr std::string_view Text = R"({
  "missions": [
    "patrol", // by day
    // Wren's
    "river",
    "relief"
  ]
}
)";
    const MCOrderedJson before = MCJsonText::Read(Text)->Value;
    CHECK_EQ(MCJsonText::Changed(Text, before, Json(R"({"missions": ["river", "relief", "patrol"]})")), R"({
  "missions": [
    // Wren's
    "river",
    "relief",
    "patrol" // by day
  ]
}
)");
    // Beside one that's new and one that's gone.
    CHECK_EQ(MCJsonText::Changed(Text, before, Json(R"({"missions": ["river", "siege", "patrol"]})")), R"({
  "missions": [
    // Wren's
    "river",
    "siege",
    "patrol" // by day
  ]
}
)");
    // The first right after the bracket, and all of them on a line.
    constexpr std::string_view Beside = "{ \"missions\": [\"patrol\", // by day\n    \"river\"] }";
    CHECK_EQ(MCJsonText::Changed(Beside, Json(R"({"missions": ["patrol", "river"]})"),
                                 Json(R"({"missions": ["river", "patrol"]})")),
             "{ \"missions\": [\n    \"river\",\n    \"patrol\" // by day\n] }");
    CHECK_EQ(MCJsonText::Changed(R"({ "a": [1, 2, 3] })", Json(R"({"a": [1, 2, 3]})"), Json(R"({"a": [3, 1, 2]})")),
             R"({ "a": [3, 1, 2] })");
    CHECK_EQ(MCJsonText::Changed(R"({ "a": [1, 2, 3] })", Json(R"({"a": [1, 2, 3]})"), Json(R"({"a": [2, 3, 1]})")),
             R"({ "a": [2, 3, 1] })");
}

TEST_CASE("a text's comments are told from its words, and those another hasn't are found")
{
    constexpr std::string_view Text =
        "// One  \r\n{ \"a\": \"no // comment, \\\" nor /* this */\", /* two */ \"b\": 1 } // One\n";
    CHECK_EQ(MCJsonText::Comments(Text), (std::vector<std::string>{"// One", "/* two */", "// One"}));
    CHECK_EQ(MCJsonText::LostComments(Text, "{} // One"), (std::vector<std::string>{"/* two */", "// One"}));
    CHECK(MCJsonText::LostComments(Text, Text).empty());
    CHECK(MCJsonText::Comments("{ /* not ended").empty());
}

TEST_CASE("a new mission's text has a line a thing")
{
    const MCOrderedJson value = Json(R"({"format": 1, "none": {}, "units": {"a": {"at": [1, 2]}, "b": {"at": [3, 4],
        "orders": {"do": "patrol loop", "path": [[100, 200], [110, 210], [120, 220], [130, 230], [140, 240], [150, 250]],
        "engage": "long", "speed": "run"}}}, "zones": [[1, 2], [3, 4]], "teams": {"team 1": [[1, 2], [3, 4]]}})");
    CHECK_EQ(MCJsonText::Written(value), R"({
  "format": 1,
  "none": {},
  "units": {
    "a": { "at": [1, 2] },
    "b": {
      "at": [3, 4],
      "orders": {
        "do": "patrol loop",
        "path": [[100, 200], [110, 210], [120, 220], [130, 230], [140, 240], [150, 250]],
        "engage": "long",
        "speed": "run"
      }
    }
  },
  "zones": [[1, 2], [3, 4]],
  "teams": {
    "team 1": [[1, 2], [3, 4]]
  }
}
)");
    // Written over no text, or over one that doesn't read, it's a new one.
    CHECK_EQ(MCJsonText::Changed("", value, value), MCJsonText::Written(value));
}

TEST_CASE("a mission's text changed at random says what it was changed to, and keeps the comments of what stays")
{
    std::mt19937 random(20261225);
    const auto pick = [&random](int32_t most) { return static_cast<int32_t>(random() % static_cast<uint32_t>(most)); };
    constexpr int32_t Rounds = 3000;
    std::string text(Mission);

    for (int32_t round = 0; round < Rounds; round++)
    {
        text = After(text,
                     [&](MCOrderedJson& value)
                     {
                         MCOrderedJson& units = value["units"];
                         MCOrderedJson& zones = value["zones"];
                         const std::string name = std::format("unit {}", pick(12));

                         switch (pick(6))
                         {
                             case 0:
                                 units[name] = {{"at", {pick(400), pick(400)}}};
                                 break;
                             case 1:
                                 units.erase(name);
                                 break;
                             case 2:
                                 units["guard 1"]["at"][0] = pick(400);
                                 break;
                             case 3:
                                 zones.insert(zones.begin() + pick(static_cast<int32_t>(zones.size()) + 1),
                                              MCOrderedJson{pick(9), pick(9)});
                                 break;
                             case 4:
                             {
                                 if (!zones.empty())
                                 {
                                     zones.erase(static_cast<size_t>(pick(static_cast<int32_t>(zones.size()))));
                                 }
                                 break;
                             }
                             default:
                                 units["guard 2"]["orders"] = {{"do", "go to"}, {"path", zones}};
                                 break;
                         }
                     });
    }

    CHECK(text.contains("  // The mission, by hand.\n  \"title\": \"Pad\",   // shown in the list\n"));
    CHECK(text.contains("    /* The guards */\n    \"guard 1\": "));
    CHECK(text.contains(", // on the wall\n"));
    CHECK(text.contains("    // Comes late.\n    \"wave\": "));
}
