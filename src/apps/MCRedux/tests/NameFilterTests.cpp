#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFile.h"
#include "main/MCGameContext.h"
#include "network/MCNameFilter.h"
#include "platform/MCStringTable.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): offensive names (network/MCNameFilter.h).

namespace
{
    /// <summary>A name and its answer: its mark, or none when any name may be this one.</summary>
    struct MCNameAnswer
    {
        std::string_view Name;
        std::optional<MCNameMark> Mark;
    };

    /// <summary>The games service's own tests' names, so the game and the service answer alike.</summary>
    constexpr MCNameAnswer NameAnswers[] = {
#include "MCNameAnswers.inc"
    };

    std::string_view Said(std::optional<MCNameMark> mark)
    {
        return !mark ? "shown" : *mark == MCNameMark::Slur ? "slur" : "swearing";
    }

    /// <summary>The first name of the service's tests with <paramref name="mark"/>: these tests spell none out.</summary>
    std::string NameMarked(MCNameMark mark)
    {
        const auto name = std::ranges::find(NameAnswers, std::optional(mark), &MCNameAnswer::Mark);
        REQUIRE(name != std::end(NameAnswers));
        return std::string(name->Name);
    }

    /// <summary>The texts the FIT file <paramref name="path"/> gives as a name or a callsign.</summary>
    std::vector<std::string> NamesIn(const std::string& path)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(path.c_str()), NO_ERR);
        std::vector<uint8_t> bytes(file.FileSize());
        file.Read(bytes);
        file.Close();
        std::vector<std::string> names;
        std::istringstream lines(std::string(bytes.begin(), bytes.end()));

        for (std::string line; std::getline(lines, line);)
        {
            const size_t equals = line.find('=');

            if (equals == std::string::npos)
            {
                continue;
            }

            std::string key = line.substr(0, equals);
            std::ranges::transform(key, key.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            if (key.contains("name") || key.contains("callsign"))
            {
                names.push_back(line.substr(equals + 1));
            }
        }

        return names;
    }
}

TEST_CASE("name filter: every name in the games service's file gets its answer, as the service's own tests have it")
{
    constexpr size_t FewestNames = 200;
    CHECK(std::size(NameAnswers) > FewestNames);

    for (const MCNameAnswer& answer : NameAnswers)
    {
        MCTest::Scope name(answer.Name);
        CHECK_EQ(Said(MCNameFilter::MarkOf(answer.Name)), Said(answer.Mark));
    }

    CHECK_EQ(Said(MCNameFilter::MarkOf("")), Said(std::nullopt));
}

TEST_CASE("game: name filter: the game's pilots, 'Mechs, missions and texts all pass")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    std::set<std::string> names;

    for (const auto& archive : MCGameContext::Current().FastFiles().Files())
    {
        for (int32_t i = 0; i < archive->GetNumFiles(); i++)
        {
            const std::string path(archive->GetEntries()[static_cast<size_t>(i)].GetName());

            if (path.ends_with(".fit") || path.ends_with(".FIT"))
            {
                std::ranges::move(NamesIn(path), std::inserter(names, names.end()));
            }
        }
    }

    // MCX.EXE's texts: the 'Mechs', the weapons', the screens'.
    for (uint32_t id = 0; id <= std::numeric_limits<uint16_t>::max(); id++)
    {
        if (std::optional<std::string> text = MCStringTable::Game().Find(id))
        {
            names.insert(std::move(*text));
        }
    }

    constexpr size_t FewestNames = 1000;
    CHECK(names.size() > FewestNames);

    for (const std::string& name : names)
    {
        MCTest::Scope text(name);
        CHECK_EQ(Said(MCNameFilter::MarkOf(name)), Said(std::nullopt));
    }
}

TEST_CASE("name filter: a slur's name gives way to PLAYER and its own two digits, the same each time")
{
    const std::string slur = NameMarked(MCNameMark::Slur);
    const std::string player = MCNameFilter::PlayerName(slur);
    REQUIRE(player.starts_with("PLAYER "));
    const int number = std::stoi(player.substr(std::string_view("PLAYER ").size()));
    CHECK(number >= 10);
    CHECK(number <= 99);
    CHECK_EQ(MCNameFilter::PlayerName(slur), player);
    CHECK_EQ(MCNameFilter::PlayerName("  " + slur + " "), player);
    // The number is the letters' alone: a game's name has the same one.
    CHECK_EQ(MCNameFilter::GameName(slur), std::format("GAME {}", number));

    // Two such names have a number each (they share one about 1 time in 90).
    std::set<std::string> numbers;
    size_t slurs = 0;

    for (const MCNameAnswer& answer : NameAnswers)
    {
        MCTest::Scope name(answer.Name);
        const std::string shown = MCNameFilter::PlayerName(answer.Name);

        // Swearing is a friend's own business: only a slur's name gives way.
        if (answer.Mark != MCNameMark::Slur)
        {
            CHECK_EQ(shown, answer.Name);
            continue;
        }

        slurs++;
        numbers.insert(shown);
        // What stands in is fine itself, and doesn't change if it's checked again (by the next game it reaches).
        CHECK(!MCNameFilter::MarkOf(shown));
        CHECK_EQ(MCNameFilter::PlayerName(shown), shown);
        CHECK(!MCNameFilter::MarkOf(shown + "'s game"));
        CHECK(!MCNameFilter::MarkOf(MCNameFilter::GameName(answer.Name)));
    }

    CHECK(numbers.size() > slurs / 2);
}

TEST_CASE("name filter: accents, letters no screen shows and other alphabets' are read as a player sees them")
{
    const std::string slur = NameMarked(MCNameMark::Slur);
    const auto with = [&](std::string_view letter, std::string_view instead)
    {
        std::string name = slur;
        const size_t at = name.find(letter);
        REQUIRE(at != std::string::npos);
        return name.replace(at, letter.size(), instead);
    };

    // An accented e in UTF-8, in Windows-1252 (an older player's) and as an e with its accent after it.
    const std::string accented = with("e", "\xc3\xa9");
    CHECK(MCNameFilter::HoldsSlur(accented));
    CHECK(MCNameFilter::HoldsSlur(with("e", "\xe9")));
    CHECK(MCNameFilter::HoldsSlur(with("e", "e\xcc\x81")));
    CHECK_EQ(MCNameFilter::PlayerName(accented), MCNameFilter::PlayerName(slur));
    // A no-width space inside it, and a picture right after it.
    CHECK(MCNameFilter::HoldsSlur(with("e", "\xe2\x80\x8b"
                                            "e")));
    CHECK(MCNameFilter::HoldsSlur(slur + "\xf0\x9f\x98\x80"));

    // Ordinary names in accents, and with letters that have no plain one: the letter isn't dropped, which would leave
    // another word (this surname ends in one).
    for (const std::string_view name : {"Jos\xc3\xa9", "Jos\xe9", "Fran\xc3\xa7ois", "Bj\xc3\xb6rn", "Paki\xc4\x87",
                                        "\xc5\x81ukasz", "\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd"})
    {
        MCTest::Scope text(name);
        CHECK(!MCNameFilter::MarkOf(name));
        CHECK_EQ(MCNameFilter::PlayerName(name), name);
    }

    // A number code after another alphabet's name.
    const auto code = std::ranges::find_if(NameAnswers,
                                           [](const MCNameAnswer& answer)
                                           {
                                               return answer.Mark == MCNameMark::Slur &&
                                                      std::ranges::all_of(answer.Name, [](unsigned char c)
                                                                          { return std::isdigit(c) != 0; });
                                           });
    REQUIRE(code != std::end(NameAnswers));
    CHECK(MCNameFilter::HoldsSlur("\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd" + std::string(code->Name)));
}

TEST_CASE("name filter: a sentence keeps its words, a slur in it starred")
{
    const std::string slur = NameMarked(MCNameMark::Slur);
    const std::string stars(slur.size(), '*');
    CHECK_EQ(MCNameFilter::Starred(slur + " has left the game."), stars + " has left the game.");
    CHECK_EQ(MCNameFilter::Starred("Jos\xc3\xa9 and " + slur + "s joined " + slur),
             "Jos\xc3\xa9 and " + stars + "s joined " + stars);

    // Nothing to star: as it came, to the byte.
    const std::string swearing = NameMarked(MCNameMark::Swearing) + " has left the game.";

    for (const std::string& text :
         {swearing, std::string("BOB has left the game."), std::string("Jos\xe9 joined."), std::string()})
    {
        MCTest::Scope sentence(text);
        CHECK_EQ(MCNameFilter::Starred(text), text);
    }
}
