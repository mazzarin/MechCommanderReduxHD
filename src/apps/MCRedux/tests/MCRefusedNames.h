#pragma once

#include "MCTest.h"
#include "network/MCNameFilter.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): the names the tests of offensive names use (network/MCNameFilter.h), taken from the names the
// games service's tests read too: no test spells one out, and here only those whose numbers must never change.

namespace MCRefusedNames
{
    /// <summary>A name and its answer: its mark, or none when any name may be this one.</summary>
    struct MCNameAnswer
    {
        std::string_view Name;
        std::optional<MCNameMark> Mark;
    };

    /// <summary>The games service's own tests' names, so the game and the service answer alike.</summary>
    inline constexpr MCNameAnswer NameAnswers[] = {
#include "MCNameAnswers.inc"
    };

    /// <summary>A refused name and the number its stand-in has.</summary>
    struct MCNumbered
    {
        std::string_view Name;
        int Number;
    };

    /// <summary>Three of them, one of digits, one of two words and one of letters: their numbers as 0.9.5 gives them.</summary>
    inline constexpr MCNumbered NumberedNames[] = {{"1488", 64}, {"14 Words", 81}, {"Himmler", 55}};

    /// <summary>The first name of the service's tests with <paramref name="mark"/>.</summary>
    inline std::string NameMarked(MCNameMark mark)
    {
        const auto name = std::ranges::find(NameAnswers, std::optional(mark), &MCNameAnswer::Mark);
        REQUIRE(name != std::end(NameAnswers));
        return std::string(name->Name);
    }

    /// <summary>
    /// The first <paramref name="count"/> slurs that are one word of letters a player's box takes, and are found in no
    /// ordinary text by chance; each a player of its own (their stand-ins differ).
    /// </summary>
    inline std::vector<std::string> Slurs(size_t count)
    {
        constexpr size_t FewestLetters = 5;
        constexpr size_t PlayerBox = 16;
        std::vector<std::string> slurs;

        for (const MCNameAnswer& answer : NameAnswers)
        {
            const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; };
            const auto sameNumber = [&answer](const std::string& slur)
            { return MCNameFilter::PlayerName(slur) == MCNameFilter::PlayerName(answer.Name); };

            if (slurs.size() < count && answer.Mark == MCNameMark::Slur && answer.Name.size() >= FewestLetters &&
                answer.Name.size() <= PlayerBox && std::ranges::all_of(answer.Name, letter) &&
                std::ranges::none_of(slurs, sameNumber))
            {
                slurs.emplace_back(answer.Name);
            }
        }

        REQUIRE_EQ(slurs.size(), count);
        return slurs;
    }

    /// <summary>Whether <paramref name="text"/> has <paramref name="name"/> in it, in capitals or small letters.</summary>
    inline bool Holds(std::string_view text, std::string_view name)
    {
        return !std::ranges::search(
                    text, name, {}, [](char c) { return std::tolower(static_cast<unsigned char>(c)); },
                    [](char c) { return std::tolower(static_cast<unsigned char>(c)); })
                    .empty();
    }

    /// <summary>The messages of <paramref name="messages"/> (their bytes) with <paramref name="name"/> in them.</summary>
    inline size_t Holding(const std::vector<std::vector<uint8_t>>& messages, std::string_view name)
    {
        return static_cast<size_t>(std::ranges::count_if(
            messages, [name](const std::vector<uint8_t>& message)
            { return Holds({reinterpret_cast<const char*>(message.data()), message.size()}, name); }));
    }
}
