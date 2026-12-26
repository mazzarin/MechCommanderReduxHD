// Port-only (Redux HD; the workspace's SPEC-mission-files.md, "The command"): what the map command's play and the game it
// starts say to each other (main/MCTrialReport.h). A trial played whole: MapCommandTests.cpp.
#include "stdafx.h"

#include "MCTest.h"

#include "main/MCTrialReport.h"

namespace
{
    std::expected<MCTrialAsked, std::string> Read(const std::vector<std::string_view>& words)
    {
        return MCTrialAsked::Read(words);
    }
}

TEST_CASE("Map trial: the words that ask for one read back as they were written")
{
    for (const bool solo : {false, true})
    {
        const MCTrialAsked asked{.Name = "the yard",
                                 .Solo = solo,
                                 .Seconds = 300,
                                 .Attack = solo,
                                 .GameFolder = "C:\\Games\\Mech Commander",
                                 .UserFolder = "/tmp/a user's folder",
                                 .Report = "report \"1\".txt"};
        const std::vector<std::string> words = asked.Words();
        REQUIRE_EQ(words.size(), MCTrialAsked::WordCount);
        const std::expected<MCTrialAsked, std::string> read = Read({words.begin(), words.end()});
        REQUIRE(read.has_value());
        CHECK(read->Words() == words);
        CHECK_EQ(read->Solo, solo);
        CHECK_EQ(read->Attack, solo);
        CHECK_EQ(read->Seconds, 300);
    }

    CHECK(!Read({}).has_value());
    CHECK(!Read({"match", "yard", "300", "stand", "game", "user"}).has_value());
    CHECK(!Read({"mach", "yard", "300", "stand", "game", "user", "report"}).has_value());
    CHECK(!Read({"match", "yard", "300", "sit", "game", "user", "report"}).has_value());
    CHECK(!Read({"match", "yard", "300", "stand", "game", "", "report"}).has_value());

    for (const std::string_view seconds : {"", "0", "-1", "3601", "12x", "99999999999"})
    {
        CHECK(!Read({"match", "yard", seconds, "stand", "game", "user", "report"}).has_value());
    }
}

TEST_CASE("Map trial: a report's lines read back as they were written, and a broken one is passed over")
{
    const MCTrialLine full{.Event = MCTrialEvent::Withdrew,
                           .At = 61.5,
                           .Part = 513,
                           .Name = "Mad Cat \"W\"\n",
                           .Side = 2,
                           .IsPlayers = true,
                           .Cell = std::array{12, 340},
                           .Number = 0,
                           .State = std::string(MCTrialState::Withdrew),
                           .Condition = 2,
                           .Went = 7,
                           .Why = "it left"};
    const std::string text = full.Text();
    // A line each, whatever is in it.
    CHECK(text.find('\n') == std::string::npos);
    CHECK(MCTrialLine::Read(text) == std::optional(full));
    const MCTrialLine plain{.Event = MCTrialEvent::Started};
    CHECK_EQ(plain.Text(), R"({"event":"started","at":0.0})");
    CHECK(MCTrialLine::Read(plain.Text()) == std::optional(plain));

    // The game's names aren't all UTF-8.
    const std::string odd = MCTrialLine{.Event = MCTrialEvent::Note, .Why = "caf\xe9"}.Text();
    REQUIRE(MCTrialLine::Read(odd).has_value());
    CHECK_EQ(MCTrialLine::Read(odd)->Why, "caf\xef\xbf\xbd");

    // Cut short anywhere, it isn't a line.
    for (size_t length = 0; length < text.size(); length++)
    {
        CHECK(!MCTrialLine::Read(std::string_view(text).substr(0, length)).has_value());
    }

    CHECK(!MCTrialLine::Read("[]").has_value());
    CHECK(!MCTrialLine::Read(R"({"event":"danced"})").has_value());
    // What isn't as it should be is left out.
    CHECK(MCTrialLine::Read(R"({"event":"note","at":"x","part":[],"cell":[1],"state":3})") ==
          std::optional(MCTrialLine{.Event = MCTrialEvent::Note}));
}
