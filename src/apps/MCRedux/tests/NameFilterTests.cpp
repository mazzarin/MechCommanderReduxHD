#include "stdafx.h"
#include "MCRefusedNames.h"
#include "MCTest.h"
#include "TestGame.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFile.h"
#include "main/MCGameContext.h"
#include "network/MCNameFilter.h"
#include "platform/MCServiceSignaling.h"
#include "platform/MCStringTable.h"

#include <algorithm>
#include <array>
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

using MCRefusedNames::MCNameAnswer;
using MCRefusedNames::NameAnswers;
using MCRefusedNames::NameMarked;

namespace
{
    std::string_view Said(std::optional<MCNameMark> mark)
    {
        return !mark ? "shown" : *mark == MCNameMark::Slur ? "slur" : "swearing";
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
    CHECK(number >= 20);
    CHECK(number <= 87);
    CHECK_EQ(MCNameFilter::PlayerName(slur), player);
    CHECK_EQ(MCNameFilter::PlayerName("  " + slur + " "), player);
    // The number is the letters' alone: a game's name has the same one.
    CHECK_EQ(MCNameFilter::GameName(slur), std::format("GAME {}", number));

    // Written out, not worked out here: Windows and the Mac, and every version from the first that checks names, give a name
    // the same number, or a room would show one player as two.
    for (const MCRefusedNames::MCNumbered& numbered : MCRefusedNames::NumberedNames)
    {
        CHECK_EQ(MCNameFilter::PlayerName(numbered.Name), std::format("PLAYER {}", numbered.Number));
        CHECK_EQ(MCNameFilter::GameName(numbered.Name), std::format("GAME {}", numbered.Number));
    }

    // Two such names have a number each (they share one about 1 time in 68).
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

    // Spread over the 68 there are, whatever the file grows to.
    CHECK(numbers.size() > std::min<size_t>(slurs, 68) / 2);
    // Never one that some would read as a Nazi code.
    CHECK(!numbers.contains("PLAYER 14"));
    CHECK(!numbers.contains("PLAYER 18"));
    CHECK(!numbers.contains("PLAYER 88"));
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

    // An accented e in UTF-8, in Windows-1252 (an older player's) and as an e with its accent after it; one that
    // Windows-1252 has none of.
    const std::string accented = with("e", "\xc3\xa9");
    CHECK(MCNameFilter::HoldsSlur(accented));
    CHECK(MCNameFilter::HoldsSlur(with("e", "\xe9")));
    CHECK(MCNameFilter::HoldsSlur(with("e", "e\xcc\x81")));
    CHECK(MCNameFilter::HoldsSlur(with("e", "\xc4\x93")));
    CHECK_EQ(MCNameFilter::PlayerName(accented), MCNameFilter::PlayerName(slur));
    // A picture right after it.
    CHECK(MCNameFilter::HoldsSlur(slur + "\xf0\x9f\x98\x80"));

    // Inside it, what no screen draws or the chat leaves out: a no-width space, controls, a direction's mark, a filler, a
    // picture's variation, a tag. And past a NUL, where a name of MechCommander Online's is still drawn.
    using namespace std::string_view_literals;

    for (const std::string_view unseen : {"\xe2\x80\x8b"sv, "\x01"sv, "\0"sv, "\x7f"sv, "\xc2\x85"sv, "\xd8\x9c"sv,
                                          "\xe2\x80\xae"sv, "\xe3\x85\xa4"sv, "\xef\xb8\x8f"sv, "\xf3\xa0\x81\x81"sv})
    {
        MCTest::Scope character(std::format("{:#04x}", static_cast<unsigned char>(unseen.back())));
        CHECK(MCNameFilter::HoldsSlur(with("e", std::string(unseen) + "e")));
    }

    // After one of those that parts two words, a slur that must start its word to be one.
    for (const std::string& refused : MCRefusedNames::Slurs(4))
    {
        MCTest::Scope name(refused);
        CHECK(MCNameFilter::HoldsSlur("Ann" + std::string(1, '\0') + refused));
        CHECK(MCNameFilter::HoldsSlur("Ann\n" + refused));
    }

    // Ordinary names in accents, and with letters that have no plain one: the letter isn't dropped, which would leave
    // another word (this surname ends in one), nor read as another letter (a Latvian and a Polish surname).
    for (const std::string_view name :
         {"Jos\xc3\xa9", "Jos\xe9", "Fran\xc3\xa7ois", "Bj\xc3\xb6rn", "Paki\xc4\x87", "\xc5\x81ukasz",
          "\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd", "Kalni\xc5\x86\x61", "Ni\xc5\xbc\x61nkowski",
          "\xea\xb9\x80\xeb\xaf\xbc\xec\x88\x98", "\xd9\x85\xd8\xad\xd9\x85\xd8\xaf", "\xe2\x9d\xa4\xef\xb8\x8f Ann"})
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

/// <summary>
/// A letter another alphabet puts inside a slur: an older game, the games service and the chat are given the name without
/// it, which leaves the slur. So it's read that way too, wherever the letter is; a name in letters of its own language is
/// read as it was.
/// </summary>
TEST_CASE("name filter: a slur with another alphabet's letters in it is one, as it is once they're left out")
{
    for (const std::string& slur : MCRefusedNames::Slurs(4))
    {
        // Cyrillic, Chinese, Korean, Japanese (whole and half width), Arabic, and Latin letters with a mark that have no
        // plain letter here (Vietnamese, Romanian).
        for (const std::string_view letter : {"\xd0\x96", "\xe6\x9d\x8e", "\xea\xb9\x80", "\xe3\x81\x82",
                                              "\xef\xbd\xb1", "\xd8\xb9", "\xe1\xba\xa1", "\xc8\x99"})
        {
            for (size_t at = 0; at <= slur.size(); at++)
            {
                const std::string name = std::string(slur).insert(at, letter);
                MCTest::Scope scope(name);
                REQUIRE_EQ(MCServiceName(name, MCServicePlayerNameMost, {}), slur);
                CHECK(MCNameFilter::HoldsSlur(name));
                CHECK_EQ(MCNameFilter::PlayerName(name), MCNameFilter::PlayerName(slur));
            }
        }

        // Several of them, with a control among them, and beside a word of theirs.
        std::string apart;

        for (const char letter : slur)
        {
            apart += std::string(1, letter) + "\xd0\x96\x01";
        }

        CHECK(MCNameFilter::HoldsSlur(apart));
        CHECK(MCNameFilter::HoldsSlur("\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd " + apart));
    }

    // Names of two alphabets, and words of one with marks Windows-1252 has none of: Vietnamese, Romanian, Azerbaijani and
    // Igbo (which would swear without them: the games service hears that of a public game's name itself).
    for (const std::string_view name :
         {"\xe6\x9d\x8e\x41\x63\x65", "Ann\xe6\x9d\x8e\x42ob", "\xd0\x9a\xd0\xbe\xd0\xbb\xd1\x8f\x41\x63\x65",
          "\xea\xb9\x80\xeb\xaf\xbc\xec\x88\x98 Kim", "Nguy\xe1\xbb\x85n V\xc4\x83n \xc4\x90\xe1\xbb\xa9\x63",
          "\xc8\x98tefan \xc8\x9a\x65pe\xc8\x99", "M\xc9\x99mm\xc9\x99\x64ov", "As\xe1\xbb\xa5s\xe1\xbb\xa5"})
    {
        MCTest::Scope text(name);
        CHECK(!MCNameFilter::MarkOf(name));
        CHECK_EQ(MCNameFilter::PlayerName(name), name);
    }

    // Serbian surnames half in each of its alphabets: without the Cyrillic letters alone they'd be refused, but no one is
    // sent that, as their accented last letter goes too.
    for (const std::string_view name :
         {"Sp\xd0\xb0\xd1\x81i\xc4\x87", "\xc5\xa0p\xd0\xb0\xd0\xbd\xd0\xbe\xd0\xb2i\xc4\x87",
          "\xc5\xa0\xd0\xb0pi\xc4\x87"})
    {
        MCTest::Scope text(name);
        REQUIRE(!MCNameFilter::HoldsSlur(MCServiceName(name, MCServicePlayerNameMost, {})));
        CHECK(!MCNameFilter::MarkOf(name));
        CHECK_EQ(MCNameFilter::PlayerName(name), name);
    }

    // A name all of another alphabet, a number at each end: the two aren't read as one.
    const auto code = std::ranges::find_if(NameAnswers,
                                           [](const MCNameAnswer& answer)
                                           {
                                               return answer.Mark == MCNameMark::Slur && answer.Name.size() == 4 &&
                                                      std::ranges::all_of(answer.Name, [](unsigned char c)
                                                                          { return std::isdigit(c) != 0; });
                                           });
    REQUIRE(code != std::end(NameAnswers));
    CHECK(!MCNameFilter::HoldsSlur(std::string(code->Name).insert(2, "\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd")));
}

TEST_CASE("name filter: a slur in full-width letters is one, as a player reads it")
{
    // A full-width letter's UTF-8, as a Japanese keyboard types one.
    const auto wide = [](std::string_view name)
    {
        constexpr uint32_t WideFromPlain = 0xfee0;
        std::string typed;

        for (const char c : name)
        {
            std::array<char, 4> utf8{};
            typed.append(utf8.data(), SDL_UCS4ToUTF8(static_cast<uint32_t>(c) + WideFromPlain, utf8.data()));
        }

        return typed;
    };

    for (const std::string& slur : MCRefusedNames::Slurs(4))
    {
        MCTest::Scope name(slur);
        CHECK(MCNameFilter::HoldsSlur(wide(slur)));
        // Some of its letters alone, and beside plain ones.
        CHECK(MCNameFilter::HoldsSlur(wide(slur.substr(0, 1)) + slur.substr(1)));
        CHECK(MCNameFilter::HoldsSlur("Ann " + wide(slur)));
        // One more of them inside it: an older game leaves it out, as it does any letter with no plain one.
        CHECK(MCNameFilter::HoldsSlur(std::string(slur).insert(1, wide("X"))));
    }

    for (const std::string& name : {wide("FALCON"), wide("Ann"), wide("Steel") + " " + wide("Rain")})
    {
        MCTest::Scope text(name);
        CHECK(!MCNameFilter::MarkOf(name));
        CHECK_EQ(MCNameFilter::PlayerName(name), name);
    }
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
