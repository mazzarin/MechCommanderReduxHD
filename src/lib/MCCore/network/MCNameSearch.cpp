// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "network/MCNameSearch.h"

#include <algorithm>
#include <optional>

namespace
{
    /// <summary>How well a name fits what's typed, best first.</summary>
    enum class Fit
    {
        NameStarts,
        WordsStart,
        NameContains,
        ByKind,
    };

    /// <summary>A match: how well it fits and which name it is.</summary>
    struct Match
    {
        Fit How;
        size_t Index;
    };

    /// <summary>A letter in lower case; the names are the game's, in ASCII.</summary>
    char Lower(char letter)
    {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    }

    /// <summary>Whether <paramref name="letter"/> is part of a word: a letter or digit, or beyond ASCII.</summary>
    bool IsInWord(char letter)
    {
        const char lower = Lower(letter);
        return (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') ||
               static_cast<unsigned char>(letter) >= 0x80;
    }

    /// <summary>Whether <paramref name="character"/> parts two typed words.</summary>
    bool IsBlank(char character)
    {
        return character == ' ' || character == '\t';
    }

    std::string Lowered(std::string_view text)
    {
        std::string lowered(text);
        std::ranges::transform(lowered, lowered.begin(), Lower);
        return lowered;
    }

    /// <summary>The words typed, in lower case.</summary>
    std::vector<std::string> TypedWords(std::string_view typed)
    {
        std::vector<std::string> words;
        auto next = typed.begin();

        while ((next = std::find_if_not(next, typed.end(), IsBlank)) != typed.end())
        {
            const auto end = std::find_if(next, typed.end(), IsBlank);
            words.push_back(Lowered(std::string_view(next, end)));
            next = end;
        }

        return words;
    }

    /// <summary>
    /// Whether <paramref name="word"/> starts a word of <paramref name="text"/>. One that begins with a mark, as "(cermak)"
    /// does, starts where it stands.
    /// </summary>
    bool StartsWord(std::string_view text, std::string_view word)
    {
        for (size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1))
        {
            if (at == 0 || !IsInWord(text[at - 1]) || !IsInWord(word.front()))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>How <paramref name="name"/> fits the words typed, which <paramref name="phrase"/> joins; none when it doesn't.</summary>
    std::optional<Fit> FitOf(const MCSearchName& name, const std::vector<std::string>& words, std::string_view phrase)
    {
        const std::string own = Lowered(name.Name);
        const auto isInName = [&own](const std::string& word) { return own.contains(word); };

        if (std::ranges::all_of(words, isInName))
        {
            if (own.starts_with(phrase))
            {
                return Fit::NameStarts;
            }

            return std::ranges::all_of(words, [&own](const std::string& word) { return StartsWord(own, word); })
                       ? Fit::WordsStart
                       : Fit::NameContains;
        }

        const std::string kind = Lowered(name.Kind);
        const bool found =
            std::ranges::all_of(words, [&](const std::string& word) { return isInName(word) || kind.contains(word); });
        return found ? std::optional(Fit::ByKind) : std::nullopt;
    }
}

std::vector<size_t> MCSearchNames(std::span<const MCSearchName> names, std::string_view typed)
{
    const std::vector<std::string> words = TypedWords(typed);

    if (words.empty())
    {
        return {};
    }

    std::string phrase;

    for (const std::string& word : words)
    {
        phrase += (phrase.empty() ? "" : " ") + word;
    }

    std::vector<Match> matches;

    for (size_t index = 0; index < names.size(); index++)
    {
        if (const std::optional<Fit> how = FitOf(names[index], words, phrase); how.has_value())
        {
            matches.push_back({*how, index});
        }
    }

    std::ranges::stable_sort(matches, {}, &Match::How);
    std::vector<size_t> found(matches.size());
    std::ranges::transform(matches, found.begin(), &Match::Index);
    return found;
}
