#include "stdafx.h"
#include "MCTest.h"
#include "lib/MCJsonText.h"
#include "mission/MCCampaignSource.h"

#include <algorithm>
#include <format>
#include <source_location>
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

    /// <summary>Checks something of <paramref name="text"/>, which a failure shows.</summary>
    void CheckIn(bool isRight, std::string_view text, std::source_location from = std::source_location::current())
    {
        if (!isRight)
        {
            FAIL_CHECK(std::format("Line {} doesn't hold in:\n{}", from.line(), text));
        }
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

TEST_CASE("Campaign text: a new one is written as a map maker writes it")
{
    MCCampaignSource campaign{.Name = "Frontier", .Operations = {{.Name = "", .Missions = {"patrol", "river"}}}};
    CHECK_EQ(MCCampaignText(campaign), "{\n"
                                       "  \"format\": 1,\n"
                                       "  \"name\": \"Frontier\",\n"
                                       "  \"missions\": [\"patrol\", \"river\"]\n"
                                       "}\n");

    campaign.Summary = "Three days on the border.";
    campaign.Operations = {{.Name = "Border", .Missions = {"patrol", "river"}},
                           {.Name = "", .Missions = {"relief"}},
                           {.Name = "Siege", .Missions = {"siege"}},
                           {.Name = "", .Missions = {"home"}}};
    const std::string text = MCCampaignText(campaign);
    CheckIn(text.contains(R"("operations": ["Border", "", "Siege"])"), text);
    CHECK_EQ(MistakesIn(text), "");
    CHECK(MCReadCampaign(text).Campaign == campaign);

    // What isn't finished is kept as it is too: no missions yet, and an operation without any.
    campaign = {.Name = "", .Operations = {{.Name = "", .Missions = {}}}};
    CheckIn(MCCampaignText(campaign).contains("\"missions\": []"), MCCampaignText(campaign));
    campaign = {.Name = "Frontier", .Operations = {{.Name = "Border", .Missions = {}}}};
    CHECK(MCReadCampaign(MCCampaignText(campaign)).Campaign == campaign);
    campaign.Operations = {{.Name = "", .Missions = {"patrol"}}, {.Name = "Relief", .Missions = {}}};
    CHECK(MCReadCampaign(MCCampaignText(campaign)).Campaign == campaign);
}

TEST_CASE("Campaign text: one written by hand keeps its comments and its layout, but for what is another")
{
    const std::string old = R"({
    // For Wren's group.
    "format": 1,
    "name": "Frontier",
    "missions": [
        "Patrol",   // by day
        "river",    // the ford
        ["relief"]
    ],
    "operations": ["Border", ""]
}
)";
    MCCampaignReading read = MCReadCampaign(old);
    CHECK_EQ(MistakesIn(old), "");
    CHECK(read.IsWhole);
    CHECK_EQ(MCCampaignText(read.Campaign, old), old);

    MCCampaignSource campaign = read.Campaign;
    campaign.Name = "Frontier War";
    campaign.Operations[1].Missions.emplace_back("siege");
    const std::string text = MCCampaignText(campaign, old);
    CHECK(MCReadCampaign(text).Campaign == campaign);

    for (const std::string_view kept : {"// For Wren's group.", "\"Patrol\",   // by day", "\"river\",    // the ford",
                                        "[\"relief\", \"siege\"]", "\"operations\": [\"Border\", \"\"]"})
    {
        CheckIn(text.contains(kept), text);
    }

    // Two operations that were one, one after the other: the second gets a list of its own.
    campaign = read.Campaign;
    campaign.Operations.insert(campaign.Operations.begin() + 1, {.Name = "Ford", .Missions = {"river"}});
    campaign.Operations.front().Missions.pop_back();
    const std::string split = MCCampaignText(campaign, old);
    CheckIn(MCReadCampaign(split).Campaign == campaign, split);
    CheckIn(split.contains("// For Wren's group."), split);
    CheckIn(split.contains("\"Patrol\",   // by day"), split);

    // Every order of three missions in one, two and three operations comes back as it was.
    std::vector<std::string> missions = {"patrol", "relief", "river"};

    do
    {
        for (const std::vector<size_t>& cuts : std::vector<std::vector<size_t>>{{}, {1}, {2}, {1, 2}, {0}, {3}})
        {
            campaign.Operations = {{}};

            for (size_t i = 0; i <= missions.size(); i++)
            {
                if (std::ranges::contains(cuts, i))
                {
                    campaign.Operations.push_back({.Name = std::format("From {}", i), .Missions = {}});
                }

                if (i < missions.size())
                {
                    campaign.Operations.back().Missions.push_back(missions[i]);
                }
            }

            const std::string again = MCCampaignText(campaign, old);
            CheckIn(MCReadCampaign(again).Campaign == campaign, again);
            CheckIn(again.contains("// For Wren's group."), again);
            // In one list, a mission that moved has its comment with it.
            CheckIn(!cuts.empty() || MCJsonText::LostComments(old, again).empty(), again);
        }
    } while (std::ranges::next_permutation(missions).found);
}

TEST_CASE("Campaign text: only one whose every word was read is one to write again")
{
    const auto isWhole = [](std::string_view text) { return MCReadCampaign(text).IsWhole; };
    // What the campaign has all the same, whoever has it can put right.
    CHECK(isWhole("{}"));
    CHECK(isWhole(TextWith("")));
    CHECK(isWhole(R"({ "format": 1, "name": "", "missions": [] })"));
    CHECK(isWhole(R"({ "format": 1, "name": "Frontier ", "missions": ["patrol", []] })"));
    CHECK(isWhole(TextWith("\"operations\": [\"A name of an operation that is far too long for its line\"]")));

    for (const std::string_view more : {"\"sumary\": \"x\"", "\"summary\": 5", "\"operations\": \"Border\"",
                                        "\"operations\": [\"Border\", \"Relief\"]", "\"operations\": [7]"})
    {
        CheckIn(!isWhole(TextWith(more)), more);
    }

    // Names without an operation to have them.
    CHECK(!isWhole(R"({ "format": 1, "name": "Frontier", "missions": [], "operations": ["Border"] })"));
    CHECK(!isWhole(R"({ "format": 1, "name": "Frontier", "missions": ["patrol", "Patrol"] })"));
    CHECK(!isWhole(R"({ "format": 1, "name": "Frontier", "missions": ["patrol", 7] })"));
    CHECK(!isWhole(R"({ "format": 2, "name": "Frontier", "missions": ["patrol"] })"));
    CHECK(!isWhole(R"({ "format": 1, "name": "Frontier" "missions": ["patrol"] })"));
    CHECK(!isWhole("[]"));

    // What is written is whole too, with fewer operations than the old text has names for.
    const std::string named =
        R"({ "format": 1, "name": "Frontier", "missions": ["a", ["b"]], "operations": ["", ""] })";
    CHECK(isWhole(named));

    for (const std::vector<MCCampaignOperation>& fewer :
         std::vector<std::vector<MCCampaignOperation>>{{{.Name = "", .Missions = {"a", "b"}}}, {}})
    {
        const MCCampaignSource left{.Name = "Frontier", .Operations = fewer};
        const std::string text = MCCampaignText(left, named);
        CheckIn(isWhole(text) && MCReadCampaign(text).Campaign == left, text);
    }

    // Such a text isn't written over with its comments: the new one is whole.
    const MCCampaignSource campaign{.Name = "Frontier", .Operations = {{.Name = "", .Missions = {"patrol"}}}};
    CHECK_EQ(MCCampaignText(campaign, TextWith("\"sumary\": \"x\"")), MCCampaignText(campaign));
}
