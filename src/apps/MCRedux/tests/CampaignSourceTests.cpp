#include "stdafx.h"
#include "MCTest.h"
#include "mission/MCCampaignSource.h"

#include <format>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): a campaign's text (mission/MCCampaignSource.h): what it says, and its mistakes by their lines. What
// its missions are in a game's folder is the map command's (MapCommandTests.cpp).

namespace
{
    std::string MistakesIn(std::string_view text)
    {
        std::string lines;

        for (const MCTextMistake& mistake : MCReadCampaign(text).Mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    }

    /// <summary>A campaign's text of two missions, with <paramref name="more"/> after them.</summary>
    std::string TextWith(std::string_view more)
    {
        return std::format("{{ \"format\": 1, \"name\": \"Frontier\",\n\"missions\": [\"patrol\", \"river\"],\n{} }}",
                           more);
    }
}

TEST_CASE("Campaign text: its missions are read in order, and its operations")
{
    // The smallest there is: every mission in one operation, which has only its number.
    MCCampaignReading read = MCReadCampaign(R"({ "format": 1, "name": "Frontier", "missions": ["Patrol", "river"] })");
    CHECK(read.Mistakes.empty());
    CHECK_EQ(read.Campaign.Name, "Frontier");
    CHECK_EQ(read.Campaign.Summary, "");
    REQUIRE_EQ(read.Campaign.Operations.size(), 1);
    CHECK_EQ(read.Campaign.Operations[0].Name, "");
    CHECK_EQ(read.Campaign.Operations[0].Missions, (std::vector<std::string>{"patrol", "river"}));

    read = MCReadCampaign(R"({
        "format": 1,
        "name": "Frontier",
        "summary": "Three days on the border.",
        "missions": [
            "patrol", "river",
            ["relief", "convoy"],
            "siege"
        ],
        "operations": ["Border", "Relief"]
    })");
    CHECK(read.Mistakes.empty());
    CHECK_EQ(read.Campaign.Summary, "Three days on the border.");
    CHECK(read.Campaign.Operations ==
          (std::vector<MCCampaignOperation>{{.Name = "Border", .Missions = {"patrol", "river"}},
                                            {.Name = "Relief", .Missions = {"relief", "convoy"}},
                                            {.Name = "", .Missions = {"siege"}}}));
    CHECK_EQ(MCCampaignMissions(read.Campaign.Operations),
             (std::vector<std::string>{"patrol", "river", "relief", "convoy", "siege"}));
    REQUIRE_EQ(read.MissionPlaces.size(), 5);
    CHECK_EQ(read.MissionPlaces[4].Line, 8);
    CHECK_EQ(read.NamePlace.Line, 3);
}

TEST_CASE("Campaign text: a mistake is told with its line and what to write")
{
    CHECK_EQ(MistakesIn("{}"), "1: \"format\" is missing: write \"format\": 1\n"
                               "1: \"name\" is missing: write \"name\": \"what CAMPAIGNS calls it\"\n"
                               "1: \"missions\" is missing: write \"missions\": [\"the first mission\", \"the next "
                               "mission\"]\n");
    CHECK_EQ(MistakesIn("[]"), "1: a campaign must be { ... }\n");
    CHECK(MistakesIn("{ \"format\": 1,\n \"name\": \"Frontier\"\n \"missions\": [] }").starts_with("2: "));
    CHECK_EQ(MistakesIn("{ \"format\": 2, \"name\": 7 }"),
             "1: this campaign is from a later Redux HD: update to open it\n");
    CHECK_EQ(MistakesIn(TextWith("\"sumary\": \"x\"")), "3: \"sumary\" isn't known here; did you mean \"summary\"?\n");
    CHECK_EQ(MistakesIn(TextWith("\"summary\": \"Two\\nlines\"")), "3: \"summary\" must be on one line\n");
    CHECK_EQ(MistakesIn(TextWith("\"summary\": 5")), "3: \"summary\" must be a text in \"\n");
    CHECK_EQ(MistakesIn(TextWith("\"summary\": \"\xE6\x98\x9F\"")),
             "3: \"summary\" has a letter the game can't show\n");
    CHECK_EQ(
        MistakesIn(TextWith("\"operations\": [\"Border\", \"Relief\"]")),
        "3: \"operations\" has 2 names, and \"missions\" has 1 operation: put the missions of an operation in [ ]\n");
    CHECK_EQ(MistakesIn(TextWith("\"operations\": \"Border\"")), "3: \"operations\" must be a list of names in [ ]\n");
    CHECK_EQ(MistakesIn(TextWith("\"operations\": [\"A \\\"quote\\\"\"]")),
             "3: the name of operation 1 can't have a \" in it\n");
    CHECK_EQ(MistakesIn(TextWith(std::format("\"operations\": [\"{}\"]", std::string(41, 'x')))),
             "3: the name of operation 1 has 41 characters, and may have 40\n");

    const auto withMissions = [](std::string_view missions)
    { return MistakesIn(std::format("{{ \"format\": 1, \"name\": \"Frontier\",\n\"missions\": {} }}", missions)); };

    CHECK_EQ(withMissions("[\"patrol\",\n\"river\",\n\"Patrol\"]"),
             "4: \"patrol\" is in the campaign twice: it's in line 2 too\n");
    CHECK(withMissions("[]").starts_with("2: \"missions\" is empty: write "));
    CHECK(withMissions("\"patrol\"").starts_with("2: \"missions\" must be a list in [ ]: write "));
    CHECK_EQ(withMissions("[\"patrol\", []]"), "2: an operation, a list in [ ], has no missions\n");
    CHECK_EQ(withMissions("[\"patrol\", 7, [[\"river\"]]]"), "2: \"missions\" must hold the names of missions in \"\n"
                                                             "2: \"missions\" must hold the names of missions in \"\n");

    std::string many = "[\"m0\"";

    for (size_t i = 1; i <= MCCampaignLimit::Missions; i++)
    {
        many += std::format(", \"m{}\"", i);
    }

    CHECK_EQ(withMissions(many + "]"), "2: a campaign may have 100 missions\n");
    CHECK_EQ(MistakesIn("{ \"format\": 1,\n\"name\": \"\", \"missions\": [\"a\"] }"), "2: \"name\" is empty\n");
}
