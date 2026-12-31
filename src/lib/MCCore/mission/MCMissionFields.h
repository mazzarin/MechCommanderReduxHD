#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): how the parts of a mission's text are read and written. A
// structure has one description, a function that names its values; on an MCFieldReader it reads them, noting every
// mistake, and on an MCFieldWriter it writes them. For the files that describe a mission's parts
// (mission/MCMissionSource.cpp, MCMissionEvents.cpp) or a campaign of them (MCCampaignSource.cpp), and nothing else.

#include "mission/MCMissionSource.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace MCMissionFields
{
    using MCWords = std::span<const std::string_view>;
    using MCNodeRef = MCOptionalRef<const MCJsonNode>;

    inline constexpr int32_t SecondsAMinute = 60;
    inline constexpr std::string_view BuildingsKey = "buildings";
    inline constexpr std::string_view UnitsKey = "units";
    inline constexpr std::string_view ObjectivesKey = "objectives";
    /// <summary>No time at all, which MCUnitEntryTimeOf refuses.</summary>
    inline constexpr std::string_view ZeroTime = "0:00";

    /// <summary>Whether a value must be in the text, or has a starting value when it isn't.</summary>
    enum class MCNeed
    {
        Must,
        May,
    };

    /// <summary>The numbers a list of things by name may give, and the words that stand for others.</summary>
    struct MCCountRange
    {
        /// <summary>No number at all when the least is more than the most.</summary>
        int32_t Least = 0;
        int32_t Most = 0;
        MCWords Words;
        std::span<const int32_t> Numbers;
    };

    inline std::string Quoted(std::string_view word)
    {
        return std::format("\"{}\"", word);
    }

    /// <summary>"a, b or c" of <paramref name="words"/>.</summary>
    inline std::string Listed(MCWords words)
    {
        std::string text;

        for (size_t i = 0; i < words.size(); i++)
        {
            text += i == 0 ? "" : (i + 1 == words.size() ? " or " : ", ");
            text += Quoted(words[i]);
        }

        return text;
    }

    /// <summary>Lower-case letters of the alphabet: the words are plain ones.</summary>
    inline std::string Lower(std::string_view word)
    {
        std::string lower(word);
        std::ranges::transform(
            lower, lower.begin(), [](char letter)
            { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + ('a' - 'A')) : letter; });
        return lower;
    }

    /// <summary>The words of a mission's sides.</summary>
    inline MCWords SidesOf(MCMissionKind kind)
    {
        return kind == MCMissionKind::Match ? MCWords(MCMissionWords::MatchSides) : MCWords(MCMissionWords::SoloSides);
    }

    /// <summary>
    /// Reads the members of one object of a mission's text into a structure's values, noting every mistake. Its
    /// functions have <see cref="MCFieldWriter"/>'s names and values, so one description (<see cref="Describe"/>) of
    /// each structure both reads and writes it.
    /// </summary>
    class MCFieldReader
    {
    public:
        MCFieldReader(const MCTextPlaces& places, const MCJsonNode& node, std::string path, MCMissionReading& reading)
            : _places(places), _node(node), _path(std::move(path)), _reading(reading)
        {
        }

        /// <summary>The words down to here, for a mistake: "units, guard 1".</summary>
        void Mistake(size_t at, std::string_view what) const
        {
            std::string where = _path;
            std::ranges::replace(where, '/', ',');
            const std::string named = where.empty() ? std::string(what) : std::format("{}: {}", Spaced(where), what);
            _reading.Mistakes.push_back({.At = _places.Of(at), .What = named});
        }

        void Text(std::string_view key, std::string& value, MCNeed need, size_t most, std::string_view = "")
        {
            const MCNodeRef node = Member(key, need);

            if (!node.has_value())
            {
                return;
            }

            if (!node->get().Value.is_string())
            {
                Mistake(node->get().Start, std::format("{} must be a text in \"", Quoted(key)));
                return;
            }

            const auto text = node->get().Value.get<std::string>();
            const std::optional<std::string> letters = MCWindows1252::BytesOf(text);

            if (!letters.has_value())
            {
                Mistake(node->get().Start,
                        std::format("{} has a letter the game can't show: {}", Quoted(key), Quoted(OddLetterOf(text))));
            }
            else if (letters->size() > most)
            {
                Mistake(node->get().Start,
                        std::format("{} has {} characters, and may have {}", Quoted(key), letters->size(), most));
            }
            else if (text.empty() && need == MCNeed::Must)
            {
                Mistake(node->get().Start, std::format("{} is empty", Quoted(key)));
            }

            value = text;
        }

        /// <summary>A text that is something else when it's empty than when it isn't there.</summary>
        void Text(std::string_view key, std::optional<std::string>& value, size_t most)
        {
            if (_node.Find(key).has_value())
            {
                Text(key, value.emplace(), MCNeed::May, most);
            }
            else
            {
                // Known here all the same.
                static_cast<void>(Member(key, MCNeed::May));
            }
        }

        void Number(std::string_view key, int32_t& value, int32_t least, int32_t most, int32_t = 0)
        {
            if (const MCNodeRef node = Member(key, MCNeed::May); node.has_value())
            {
                value = NumberOf(node->get(), key, least, most).value_or(value);
            }
        }

        void Flag(std::string_view key, bool& value, bool = false)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            if (!node->get().Value.is_boolean())
            {
                Mistake(node->get().Start, std::format("{} must be true or false", Quoted(key)));
                return;
            }

            value = node->get().Value.get<bool>();
        }

        /// <summary>One of <paramref name="words"/>, kept as its place among them.</summary>
        void Word(std::string_view key, int32_t& value, MCWords words, MCNeed need, int32_t = 0)
        {
            if (const MCNodeRef node = Member(key, need); node.has_value())
            {
                value = WordOf(node->get(), key, words).value_or(value);
            }
        }

        void Word(std::string_view key, std::optional<int32_t>& value, MCWords words)
        {
            if (const MCNodeRef node = Member(key, MCNeed::May); node.has_value())
            {
                value = WordOf(node->get(), key, words);
            }
        }

        /// <summary>A word that stands for one of <paramref name="numbers"/>, or a number.</summary>
        void WordOrNumber(std::string_view key, int32_t& value, MCWords words, std::span<const int32_t> numbers,
                          int32_t most, int32_t = 0)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            if (node->get().Value.is_string())
            {
                const std::optional<int32_t> word = WordOf(node->get(), key, words);
                value = word.has_value() ? numbers[static_cast<size_t>(*word)] : value;
            }
            else
            {
                value = NumberOf(node->get(), key, 0, most).value_or(value);
            }
        }

        /// <summary>A time in seconds: a number of minutes, or minutes and seconds ("12:30").</summary>
        void Minutes(std::string_view key, int32_t& value, int32_t least, int32_t most)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            const MCOrderedJson& given = node->get().Value;
            const std::optional<int32_t> time =
                given.is_string() ? MCMinutesOf(given.get<std::string>(), most * SecondsAMinute) : std::nullopt;

            if (time.has_value() && *time >= least * SecondsAMinute)
            {
                value = *time;
            }
            else if (given.is_number_integer() &&
                     (given == 0 || (given.get<int64_t>() >= least && given.get<int64_t>() <= most)))
            {
                value = given.get<int32_t>() * SecondsAMinute;
            }
            else
            {
                Mistake(node->get().Start,
                        std::format("{} must be 0 for none, or {} to {} minutes", Quoted(key), least, most));
            }
        }

        /// <summary>When a unit comes in: "3:00", "asleep" or "never".</summary>
        void Entry(std::string_view key, int32_t& value)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            const std::string text = node->get().Value.is_string() ? node->get().Value.get<std::string>() : "";
            const std::optional<int32_t> time = MCUnitEntryTimeOf(text);

            if (Lower(text) == MCMissionWords::Never)
            {
                value = MCUnitEntry::OutOfPlay;
            }
            else if (Lower(text) == MCMissionWords::Asleep)
            {
                value = MCUnitEntry::Asleep;
            }
            else if (time.has_value())
            {
                value = *time;
            }
            else
            {
                Mistake(node->get().Start,
                        std::format("{} must be minutes and seconds, as \"3:00\", up to {}, or \"asleep\" or \"never\"",
                                    Quoted(key), Quoted(MCUnitEntryTimeText(MCUnitEntry::Latest))));
            }
        }

        void Cell(std::string_view key, MCMapCell& value)
        {
            if (const MCNodeRef node = Member(key, MCNeed::Must); node.has_value())
            {
                value = CellOf(node->get(), key).value_or(value);
            }
        }

        void Cell(std::string_view key, std::optional<MCMapCell>& value)
        {
            if (const MCNodeRef node = Member(key, MCNeed::May); node.has_value())
            {
                value = CellOf(node->get(), key);
            }
        }

        void Cells(std::string_view key, std::vector<MCMapCell>& cells, size_t most)
        {
            const MCNodeRef node = ListMember(key, most, "places");

            if (!node.has_value())
            {
                return;
            }

            for (const MCJsonNode& item : node->get().Items)
            {
                NotePlace(std::format("{}/{}", key, cells.size()), item.Start);
                // One that isn't a place keeps its number, and its mistake is noted.
                cells.push_back(CellOf(item, key).value_or(MCMapCell{}));
            }
        }

        /// <summary>Where the units of a drop zone after the first stand from it: all of them.</summary>
        void Offsets(std::string_view key, std::optional<MCDropZone::Square>& offsets, int32_t most)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            const auto isOffset = [most](const MCOrderedJson& value)
            {
                return value.is_array() && value.size() == 2 &&
                       std::ranges::all_of(value,
                                           [most](const MCOrderedJson& number)
                                           {
                                               return number.is_number_integer() && number.get<int64_t>() >= -most &&
                                                      number.get<int64_t>() <= most;
                                           });
            };

            const MCOrderedJson& given = node->get().Value;

            if (!given.is_array() || given.size() != MCDropZone::Others || !std::ranges::all_of(given, isOffset))
            {
                Mistake(node->get().Start, std::format("{} must be {} places [x, y] in [ ], each number from {} to {}",
                                                       Quoted(key), MCDropZone::Others, -most, most));
                return;
            }

            MCDropZone::Square& all = offsets.emplace();

            for (size_t i = 0; i < all.size(); i++)
            {
                all[i] = {.X = given[i][0].get<int32_t>(), .Y = given[i][1].get<int32_t>()};
            }
        }

        /// <summary>
        /// Things that each have a place: the place alone, or a structure with it and what <paramref name="describe"/>
        /// says.
        /// </summary>
        template <typename T, typename Describer>
        void Places(std::string_view key, std::vector<T>& values, size_t most, Describer&& describe)
        {
            const MCNodeRef node = ListMember(key, most, "places");

            for (size_t i = 0; node.has_value() && i < node->get().Items.size(); i++)
            {
                const MCJsonNode& item = node->get().Items[i];
                const std::string path = std::format("{}/{}", key, i);
                T value;

                if (item.Value.is_object())
                {
                    Inside(item, path, value,
                           [&describe](auto& inside, auto& thing)
                           {
                               inside.Cell("at", thing.At);
                               describe(inside, thing);
                           });
                }
                else
                {
                    NotePlace(path, item.Start);
                    // One that isn't a place keeps its number, and its mistake is noted.
                    value.At = CellOf(item, key).value_or(MCMapCell{});
                }

                values.push_back(std::move(value));
            }
        }

        /// <summary>Names of other things, each once, checked once the whole text is read.</summary>
        void Names(std::string_view key, std::vector<std::string>& names, size_t most)
        {
            const MCNodeRef node = ListMember(key, most, "names");
            size_t index = 0;

            if (!node.has_value())
            {
                return;
            }

            for (const MCJsonNode& item : node->get().Items)
            {
                NotePlace(std::format("{}/{}", key, index++), item.Start);
                const std::string name = item.Value.is_string() ? item.Value.get<std::string>() : "";

                if (name.empty())
                {
                    Mistake(item.Start, std::format("{} must hold names in \"", Quoted(key)));
                }
                else if (std::ranges::contains(names, name))
                {
                    Mistake(item.Start, std::format("{} names {} twice", Quoted(key), Quoted(name)));
                }

                names.push_back(name);
            }
        }

        /// <summary>A value of a shape of its own, which <paramref name="read"/> is given when the text has it.</summary>
        template <typename Reads> void Own(std::string_view key, MCNeed need, Reads&& read)
        {
            if (const MCNodeRef node = Member(key, need); node.has_value())
            {
                read(node->get());
            }
        }

        /// <summary>How many of each thing, by its name: an object with a number or a word each.</summary>
        void Counts(std::string_view key, std::vector<MCNamedCount>& counts, const MCCountRange& range)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            if (!node->get().Value.is_object())
            {
                Mistake(node->get().Start, std::format("{} must be {{ \"name\": number }}", Quoted(key)));
                return;
            }

            for (const MCJsonNode& item : node->get().Items)
            {
                NotePlace(std::format("{}/{}", key, item.Key), item.KeyStart);

                if (std::ranges::contains(counts, Lower(item.Key),
                                          [](const MCNamedCount& count) { return Lower(count.Name); }))
                {
                    Mistake(item.KeyStart, std::format("{} is given twice", Quoted(item.Key)));
                }

                counts.push_back({.Name = item.Key, .Count = CountOf(item, range).value_or(range.Least)});
            }
        }

        /// <summary>A list that is something else when it's empty than when it isn't there.</summary>
        void Counts(std::string_view key, std::optional<std::vector<MCNamedCount>>& counts, const MCCountRange& range)
        {
            if (_node.Find(key).has_value())
            {
                Counts(key, counts.emplace(), range);
            }
            else
            {
                // Known here all the same.
                static_cast<void>(Member(key, MCNeed::May));
            }
        }

        /// <summary>A structure of its own, its members described by <paramref name="describe"/>.</summary>
        template <typename T, typename Describer> void Thing(std::string_view key, T& value, Describer&& describe)
        {
            if (const MCNodeRef node = Member(key, MCNeed::May); node.has_value())
            {
                Inside(node->get(), key, value, describe);
            }
        }

        /// <summary>Things by name, an object with a member each.</summary>
        template <typename T, typename Describer>
        void Named(std::string_view key, std::vector<T>& values, Describer&& describe)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            if (!node->get().Value.is_object())
            {
                Mistake(node->get().Start, std::format("{} must be {{ \"name\": {{ ... }} }}", Quoted(key)));
                return;
            }

            for (const MCJsonNode& item : node->get().Items)
            {
                if (const size_t letters = MCWindows1252::LengthOf(item.Key);
                    letters == 0 || letters > MCMissionLimit::Name)
                {
                    Mistake(item.KeyStart,
                            std::format("a name in {} has 1 to {} characters", Quoted(key), MCMissionLimit::Name));
                }

                T value;
                value.Name = item.Key;
                Inside(item, std::format("{}/{}", key, item.Key), value, describe);
                values.push_back(std::move(value));
            }
        }

        /// <summary>
        /// One structure, or a list in [ ] of the <paramref name="first"/> and those that come <paramref name="then"/>.
        /// </summary>
        template <typename T, typename Describer>
        void OneOrMore(std::string_view key, T& first, std::vector<T>& then, size_t most, Describer&& describe)
        {
            if (const MCNodeRef node = _node.Find(key); !node.has_value() || !node->get().Value.is_array())
            {
                Thing(key, first, describe);
                return;
            }

            std::vector<T> all;
            List(key, all, most, describe);

            if (!all.empty())
            {
                first = std::move(all.front());
                then.assign(std::make_move_iterator(all.begin() + 1), std::make_move_iterator(all.end()));
            }
        }

        template <typename T, typename Describer>
        void List(std::string_view key, std::vector<T>& values, size_t most, Describer&& describe)
        {
            const MCNodeRef node = ListMember(key, most, "of them");

            for (size_t i = 0; node.has_value() && i < node->get().Items.size(); i++)
            {
                T value;
                Inside(node->get().Items[i], std::format("{}/{}", key, i + 1), value, describe);
                values.push_back(std::move(value));
            }
        }

        /// <summary>A match map's options: a member each, in the launcher's words.</summary>
        void Options(std::string_view key, std::vector<MCMapOptionValue>& options)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return;
            }

            if (!node->get().Value.is_object())
            {
                Mistake(node->get().Start, std::format("{} must be {{ \"name\": \"value\" }}", Quoted(key)));
                return;
            }

            std::vector<std::string> keys;
            std::ranges::transform(MCMapOptionKeys, std::back_inserter(keys),
                                   [](const MCMapOptionKey& option) { return Lower(option.Label); });
            const std::vector<std::string_view> known(keys.begin(), keys.end());

            for (const MCJsonNode& item : node->get().Items)
            {
                const auto found = std::ranges::find(keys, Lower(item.Key));

                if (found == keys.end())
                {
                    Unknown(item, known);
                    continue;
                }

                const MCMapOptionKey& option = MCMapOptionKeys[static_cast<size_t>(found - keys.begin())];

                if (const std::optional<int32_t> word = WordOf(item, item.Key, option.Values); word.has_value())
                {
                    options.push_back({.Key = std::string(option.Key),
                                       .Value = std::string(option.Values[static_cast<size_t>(*word)])});
                }
            }
        }

        /// <summary>
        /// The one of <paramref name="words"/> that is a member here, as its place among them: what kind of thing this
        /// is, the member its first value. False for none of them, which is then its one mistake.
        /// </summary>
        bool Kind(MCWords words, int32_t& value)
        {
            std::vector<std::string_view> found;

            for (const MCJsonNode& item : _node.Items)
            {
                if (const auto word = std::ranges::find(words, item.Key); word != words.end())
                {
                    value = found.empty() ? static_cast<int32_t>(word - words.begin()) : value;
                    found.push_back(*word);
                }
            }

            if (found.size() > 1)
            {
                Mistake(_node.Start, std::format("{} and {} are two things: give each its own {{ }}", Quoted(found[0]),
                                                 Quoted(found[1])));
                _asked.insert(_asked.end(), found.begin(), found.end());
            }
            else if (found.empty())
            {
                // What is there may be one of them misspelled: the nearest, or all of them.
                for (const MCJsonNode& item : _node.Items)
                {
                    if (const std::optional<std::string_view> nearest =
                            MCNearestWord(item.Key, {words.begin(), words.end()});
                        nearest.has_value())
                    {
                        Mistake(item.KeyStart, std::format("{} isn't known here; did you mean {}?", Quoted(item.Key),
                                                           Quoted(*nearest)));
                        AskAll();
                        return false;
                    }
                }

                Mistake(_node.Start, std::format("this must have {}", Listed(words)));
                AskAll();
            }

            return !found.empty();
        }

        /// <summary>A time in minutes and seconds ("12:30"), from 0:00 where <paramref name="least"/> is 0.</summary>
        void Clock(std::string_view key, int32_t& value, int32_t least)
        {
            const MCNodeRef node = Member(key, MCNeed::Must);

            if (!node.has_value())
            {
                return;
            }

            const std::string text = node->get().Value.is_string() ? node->get().Value.get<std::string>() : "";
            const std::optional<int32_t> time = text == ZeroTime ? 0 : MCUnitEntryTimeOf(text);

            if (!time.has_value() || *time < least)
            {
                Mistake(node->get().Start, std::format("{} must be minutes and seconds, as \"3:00\", up to {}",
                                                       Quoted(key), Quoted(MCUnitEntryTimeText(MCUnitEntry::Latest))));
                return;
            }

            value = *time;
        }

        /// <summary>One of two words: whether it's the first.</summary>
        void Either(std::string_view key, bool& isFirst, MCWords words, MCNeed need, bool = true)
        {
            int32_t word = isFirst ? 0 : 1;
            Word(key, word, words, need);
            isFirst = word == 0;
        }

        /// <summary>A number, or a list of them.</summary>
        void Numbers(std::string_view key, std::vector<int32_t>& numbers, int32_t least, int32_t most)
        {
            const MCNodeRef node = Member(key, MCNeed::Must);

            if (!node.has_value())
            {
                return;
            }

            const bool isOne = !node->get().Value.is_array();

            for (const MCJsonNode& item : isOne ? std::vector{node->get()} : node->get().Items)
            {
                if (const std::optional<int32_t> number = NumberOf(item, key, least, most); number.has_value())
                {
                    numbers.push_back(*number);
                }
            }

            if (!isOne && node->get().Items.empty())
            {
                Empty(key);
            }
        }

        /// <summary>A name, or a list of them.</summary>
        void NameOrNames(std::string_view key, std::vector<std::string>& names, size_t most)
        {
            if (const MCNodeRef node = _node.Find(key); node.has_value() && node->get().Value.is_string())
            {
                Text(key, names.emplace_back(), MCNeed::Must, MCMissionLimit::Name);
                return;
            }

            Names(key, names, most);

            if (names.empty())
            {
                Empty(key);
            }
        }

        /// <summary>
        /// Buildings' names, and the cells of what has none: one, or a list of them. A cell can have its shift too, for a
        /// place: [120, 140, 12, -5].
        /// </summary>
        void Things(std::string_view key, std::vector<MCEventThing>& things, size_t most)
        {
            const MCNodeRef node = Member(key, MCNeed::Must);

            if (!node.has_value())
            {
                return;
            }

            const MCOrderedJson& given = node->get().Value;

            // A cell is a list too, of numbers.
            if (!given.is_array() || (!given.empty() && given[0].is_number()))
            {
                things.push_back(ThingOf(node->get(), key));
                return;
            }

            if (node->get().Items.size() > most)
            {
                Mistake(node->get().Items[most].Start,
                        std::format("{} has {} names, and may have {}", Quoted(key), node->get().Items.size(), most));
            }

            for (const MCJsonNode& item : node->get().Items)
            {
                NotePlace(std::format("{}/{}", key, things.size()), item.Start);
                things.push_back(ThingOf(item, key));
            }

            if (things.empty())
            {
                Empty(key);
            }
        }

        /// <summary>One of <paramref name="words"/>, or the names of units: one, or a list of them.</summary>
        void WordOrNames(std::string_view key, std::optional<int32_t>& word, std::vector<std::string>& names,
                         MCWords words, size_t most)
        {
            const MCNodeRef node = _node.Find(key);
            const std::string text =
                node.has_value() && node->get().Value.is_string() ? Lower(node->get().Value.get<std::string>()) : "";

            if (const auto found = std::ranges::find(words, text); found != words.end())
            {
                static_cast<void>(Member(key, MCNeed::Must));
                word = static_cast<int32_t>(found - words.begin());
                return;
            }

            if (!node.has_value())
            {
                Mistake(_node.Start, std::format("{} is missing", Quoted(key)));
            }

            NameOrNames(key, names, most);
        }

        /// <summary>One structure in { }, or a list of them in [ ]: at least one where it's needed.</summary>
        template <typename T, typename Describer>
        void OneOrList(std::string_view key, std::vector<T>& values, size_t most, MCNeed need, Describer&& describe)
        {
            if (const MCNodeRef node = _node.Find(key); node.has_value() && node->get().Value.is_array())
            {
                List(key, values, most, describe);

                if (values.empty())
                {
                    Empty(key);
                }
            }
            else if (const MCNodeRef one = Member(key, need); one.has_value())
            {
                Inside(one->get(), key, values.emplace_back(), describe);
            }
        }

        /// <summary>Notes the members nothing asked for: the last call.</summary>
        void Done() const
        {
            for (const MCJsonNode& item : _node.Items)
            {
                if (!std::ranges::contains(_asked, item.Key))
                {
                    Unknown(item, _asked);
                }
            }
        }

    private:
        void Empty(std::string_view key) const
        {
            if (const MCNodeRef node = _node.Find(key); node.has_value())
            {
                Mistake(node->get().Start, std::format("{} is empty", Quoted(key)));
            }
        }

        /// <summary>Takes every member as asked for: what this is isn't known, nor so what it may have.</summary>
        void AskAll() { std::ranges::transform(_node.Items, std::back_inserter(_asked), &MCJsonNode::Key); }

        MCEventThing ThingOf(const MCJsonNode& node, std::string_view key) const
        {
            if (!node.Value.is_string())
            {
                return PlaceOf(node, key);
            }

            const auto name = node.Value.get<std::string>();

            if (name.empty())
            {
                Mistake(node.Start, std::format("{} must hold names in \"", Quoted(key)));
            }

            return {.Name = name};
        }

        /// <summary>A cell, and how far from its middle: [120, 140] or [120, 140, 12, -5].</summary>
        MCEventThing PlaceOf(const MCJsonNode& node, std::string_view key) const
        {
            constexpr size_t Shifted = 4;
            const MCOrderedJson& given = node.Value;

            if (!given.is_array() || given.size() != Shifted)
            {
                return {.Cell = CellOf(node, key)};
            }

            const auto fits = [&given](size_t place, int64_t least, int64_t most)
            {
                return given[place].is_number_integer() && given[place].get<int64_t>() >= least &&
                       given[place].get<int64_t>() <= most;
            };

            constexpr int32_t Last = MCMissionLimit::Cells - 1;
            constexpr int32_t Shift = MCEventLimit::Shift;

            if (!fits(0, 0, Last) || !fits(1, 0, Last) || !fits(2, -Shift, Shift) || !fits(3, -Shift, Shift))
            {
                Mistake(node.Start,
                        std::format(
                            "a place in {} must be [column, row, shift x, shift y]: the first two from 0 to {}, the "
                            "others from {} to {}",
                            Quoted(key), Last, -Shift, Shift));
                return {};
            }

            return {.Cell = MCMapCell{.Col = given[0].get<int32_t>(), .Row = given[1].get<int32_t>()},
                    .ShiftX = given[2].get<int32_t>(),
                    .ShiftY = given[3].get<int32_t>()};
        }

        /// <summary>The first character of <paramref name="text"/> the game's fonts don't have.</summary>
        static std::string OddLetterOf(std::string_view text)
        {
            constexpr uint8_t FollowMask = 0xc0;
            constexpr uint8_t Follow = 0x80;

            while (!text.empty())
            {
                size_t length = 1;

                while (length < text.size() && (static_cast<uint8_t>(text[length]) & FollowMask) == Follow)
                {
                    length++;
                }

                if (!MCWindows1252::BytesOf(text.substr(0, length)).has_value())
                {
                    return std::string(text.substr(0, length));
                }

                text.remove_prefix(length);
            }

            return {};
        }

        static std::string Spaced(std::string_view path)
        {
            std::string text;

            for (const char letter : path)
            {
                text += letter == ',' ? ", " : std::string(1, letter);
            }

            return text;
        }

        void Unknown(const MCJsonNode& item, const std::vector<std::string_view>& known) const
        {
            const std::optional<std::string_view> nearest = MCNearestWord(item.Key, known);
            Mistake(item.KeyStart,
                    nearest.has_value()
                        ? std::format("{} isn't known here; did you mean {}?", Quoted(item.Key), Quoted(*nearest))
                        : std::format("{} isn't known here; it may have {}", Quoted(item.Key), Listed(known)));
        }

        void NotePlace(std::string_view key, size_t at) const
        {
            _reading.Places.emplace(_path.empty() ? std::string(key) : std::format("{}/{}", _path, key),
                                    _places.Of(at));
        }

        MCNodeRef Member(std::string_view key, MCNeed need)
        {
            _asked.push_back(key);
            const MCNodeRef node = _node.Find(key);

            if (node.has_value())
            {
                NotePlace(key, node->get().KeyStart);
            }
            else if (need == MCNeed::Must)
            {
                Mistake(_node.Start, std::format("{} is missing", Quoted(key)));
            }

            return node;
        }

        MCNodeRef ListMember(std::string_view key, size_t most, std::string_view what)
        {
            const MCNodeRef node = Member(key, MCNeed::May);

            if (!node.has_value())
            {
                return std::nullopt;
            }

            if (!node->get().Value.is_array())
            {
                Mistake(node->get().Start, std::format("{} must be a list in [ ]", Quoted(key)));
                return std::nullopt;
            }

            if (node->get().Items.size() > most)
            {
                Mistake(node->get().Items[most].Start, std::format("{} has {} {}, and may have {}", Quoted(key),
                                                                   node->get().Items.size(), what, most));
            }

            return node;
        }

        template <typename T, typename Describer>
        void Inside(const MCJsonNode& node, std::string_view key, T& value, Describer&& describe) const
        {
            MCFieldReader inside(_places, node, _path.empty() ? std::string(key) : std::format("{}/{}", _path, key),
                                 _reading);
            NotePlace(key, node.KeyStart != 0 ? node.KeyStart : node.Start);

            if (!node.Value.is_object())
            {
                inside.Mistake(node.Start, "this must be { ... }");
                return;
            }

            describe(inside, value);
            inside.Done();
        }

        std::optional<int32_t> NumberOf(const MCJsonNode& node, std::string_view key, int32_t least, int32_t most) const
        {
            if (!node.Value.is_number_integer() || node.Value.get<int64_t>() < least ||
                node.Value.get<int64_t>() > most)
            {
                Mistake(node.Start, std::format("{} must be a whole number from {} to {}", Quoted(key), least, most));
                return std::nullopt;
            }

            return node.Value.get<int32_t>();
        }

        std::optional<int32_t> CountOf(const MCJsonNode& node, const MCCountRange& range) const
        {
            const std::string word = node.Value.is_string() ? Lower(node.Value.get<std::string>()) : "";

            if (const auto found = std::ranges::find(range.Words, word); found != range.Words.end())
            {
                return range.Numbers[static_cast<size_t>(found - range.Words.begin())];
            }

            if (range.Words.empty())
            {
                return NumberOf(node, node.Key, range.Least, range.Most);
            }

            if (node.Value.is_number_integer() && node.Value.get<int64_t>() >= range.Least &&
                node.Value.get<int64_t>() <= range.Most)
            {
                return node.Value.get<int32_t>();
            }

            const std::string orNumber = range.Least <= range.Most
                                             ? std::format(", or a whole number from {} to {}", range.Least, range.Most)
                                             : "";
            Mistake(node.Start, std::format("{} must be {}{}", Quoted(node.Key), Listed(range.Words), orNumber));
            return std::nullopt;
        }

        std::optional<int32_t> WordOf(const MCJsonNode& node, std::string_view key, MCWords words) const
        {
            const std::string word = node.Value.is_string() ? Lower(node.Value.get<std::string>()) : "";
            const auto found = std::ranges::find(words, word);

            if (found != words.end())
            {
                return static_cast<int32_t>(found - words.begin());
            }

            const std::optional<std::string_view> nearest = MCNearestWord(word, {words.begin(), words.end()});
            Mistake(node.Start, nearest.has_value() ? std::format("{} can't be {}; did you mean {}?", Quoted(key),
                                                                  node.Value.dump(), Quoted(*nearest))
                                                    : std::format("{} must be {}", Quoted(key), Listed(words)));
            return std::nullopt;
        }

        std::optional<MCMapCell> CellOf(const MCJsonNode& node, std::string_view key) const
        {
            const auto fits = [](const MCOrderedJson& value)
            {
                return value.is_number_integer() && value.get<int64_t>() >= 0 &&
                       value.get<int64_t>() < MCMissionLimit::Cells;
            };

            if (!node.Value.is_array() || node.Value.size() != 2 || !std::ranges::all_of(node.Value, fits))
            {
                Mistake(node.Start, std::format("a place in {} must be [column, row], each from 0 to {}", Quoted(key),
                                                MCMissionLimit::Cells - 1));
                return std::nullopt;
            }

            return MCMapCell{.Col = node.Value[0].get<int32_t>(), .Row = node.Value[1].get<int32_t>()};
        }

        const MCTextPlaces& _places;
        const MCJsonNode& _node;
        std::string _path;
        MCMissionReading& _reading;
        std::vector<std::string_view> _asked;
    };

    /// <summary>
    /// Writes a structure's values as the members of an object, leaving out those at their starting value:
    /// <see cref="MCFieldReader"/>'s other half.
    /// </summary>
    class MCFieldWriter
    {
    public:
        MCOrderedJson Object = MCOrderedJson::object();

        void Text(std::string_view key, const std::string& value, MCNeed need, size_t, std::string_view start = "")
        {
            Put(key, value, need == MCNeed::Must || value != start);
        }

        void Text(std::string_view key, const std::optional<std::string>& value, size_t)
        {
            Put(key, value.value_or(""), value.has_value());
        }

        void Number(std::string_view key, int32_t value, int32_t, int32_t, int32_t start = 0)
        {
            Put(key, value, value != start);
        }

        void Flag(std::string_view key, bool value, bool start = false) { Put(key, value, value != start); }

        void Word(std::string_view key, int32_t value, MCWords words, MCNeed need, int32_t start = 0)
        {
            Put(key, WordAt(words, value), need == MCNeed::Must || value != start);
        }

        void Word(std::string_view key, const std::optional<int32_t>& value, MCWords words)
        {
            Put(key, WordAt(words, value.value_or(0)), value.has_value());
        }

        void WordOrNumber(std::string_view key, int32_t value, MCWords words, std::span<const int32_t> numbers, int32_t,
                          int32_t start = 0)
        {
            const auto found = std::ranges::find(numbers, value);
            Put(key,
                found != numbers.end() ? MCOrderedJson(WordAt(words, static_cast<int32_t>(found - numbers.begin())))
                                       : MCOrderedJson(value),
                value != start);
        }

        void Minutes(std::string_view key, int32_t value, int32_t, int32_t)
        {
            const bool whole = value % SecondsAMinute == 0;
            Put(key, whole ? MCOrderedJson(value / SecondsAMinute) : MCOrderedJson(MCUnitEntryTimeText(value)),
                value != 0);
        }

        void Entry(std::string_view key, int32_t value)
        {
            Put(key, MCMissionWords::EntryText(value), value != MCUnitEntry::InPlay);
        }

        void Cell(std::string_view key, const MCMapCell& value) { Put(key, Json(value), true); }

        void Cell(std::string_view key, const std::optional<MCMapCell>& value)
        {
            Put(key, Json(value.value_or(MCMapCell{})), value.has_value());
        }

        void Cells(std::string_view key, const std::vector<MCMapCell>& cells, size_t)
        {
            MCOrderedJson list = MCOrderedJson::array();
            std::ranges::transform(cells, std::back_inserter(list), Json);
            Put(key, std::move(list), !cells.empty());
        }

        void Offsets(std::string_view key, const std::optional<MCDropZone::Square>& offsets, int32_t)
        {
            MCOrderedJson list = MCOrderedJson::array();

            for (const MCDropZone::Offset& offset : offsets.value_or(MCDropZone::Square{}))
            {
                list.push_back(MCOrderedJson::array({offset.X, offset.Y}));
            }

            Put(key, std::move(list), offsets.has_value());
        }

        template <typename T, typename Describer>
        void Places(std::string_view key, const std::vector<T>& values, size_t, Describer&& describe)
        {
            MCOrderedJson list = MCOrderedJson::array();

            for (const T& value : values)
            {
                const MCOrderedJson more = Written(value, describe);
                MCOrderedJson thing = Json(value.At);

                if (!more.empty())
                {
                    thing = MCOrderedJson::object();
                    thing["at"] = Json(value.At);
                    thing.update(more);
                }

                list.push_back(std::move(thing));
            }

            Put(key, std::move(list), !values.empty());
        }

        void Names(std::string_view key, const std::vector<std::string>& names, size_t)
        {
            Put(key, names, !names.empty());
        }

        void Counts(std::string_view key, const std::vector<MCNamedCount>& counts, const MCCountRange& range)
        {
            Put(key, CountsJson(counts, range), !counts.empty());
        }

        void Counts(std::string_view key, const std::optional<std::vector<MCNamedCount>>& counts,
                    const MCCountRange& range)
        {
            Put(key, CountsJson(counts.value_or(std::vector<MCNamedCount>()), range), counts.has_value());
        }

        template <typename T, typename Describer> void Thing(std::string_view key, const T& value, Describer&& describe)
        {
            MCOrderedJson inside = Written(value, describe);
            const bool isSaid = !inside.empty();
            Put(key, std::move(inside), isSaid);
        }

        template <typename T, typename Describer>
        void Named(std::string_view key, const std::vector<T>& values, Describer&& describe)
        {
            MCOrderedJson all = MCOrderedJson::object();

            for (const T& value : values)
            {
                all[value.Name] = Written(value, describe);
            }

            Put(key, std::move(all), !values.empty());
        }

        template <typename T, typename Describer>
        void OneOrMore(std::string_view key, const T& first, const std::vector<T>& then, size_t most,
                       Describer&& describe)
        {
            if (then.empty())
            {
                Thing(key, first, describe);
                return;
            }

            std::vector<T> all{first};
            all.insert(all.end(), then.begin(), then.end());
            List(key, all, most, describe);
        }

        template <typename T, typename Describer>
        void List(std::string_view key, const std::vector<T>& values, size_t, Describer&& describe)
        {
            MCOrderedJson all = MCOrderedJson::array();

            for (const T& value : values)
            {
                all.push_back(Written(value, describe));
            }

            Put(key, std::move(all), !values.empty());
        }

        bool Kind(MCWords, int32_t) { return true; }

        void Clock(std::string_view key, int32_t value, int32_t)
        {
            Put(key, value == 0 ? std::string(ZeroTime) : MCUnitEntryTimeText(value), true);
        }

        void Either(std::string_view key, bool isFirst, MCWords words, MCNeed need, bool start = true)
        {
            Put(key, WordAt(words, isFirst ? 0 : 1), need == MCNeed::Must || isFirst != start);
        }

        void Numbers(std::string_view key, const std::vector<int32_t>& numbers, int32_t, int32_t)
        {
            Put(key, numbers.size() == 1 ? MCOrderedJson(numbers.front()) : MCOrderedJson(numbers), true);
        }

        void NameOrNames(std::string_view key, const std::vector<std::string>& names, size_t)
        {
            Put(key, names.size() == 1 ? MCOrderedJson(names.front()) : MCOrderedJson(names), true);
        }

        void Things(std::string_view key, const std::vector<MCEventThing>& things, size_t)
        {
            MCOrderedJson list = MCOrderedJson::array();
            std::ranges::transform(things, std::back_inserter(list), [](const MCEventThing& thing)
                                   { return thing.Cell.has_value() ? PlaceJson(thing) : MCOrderedJson(thing.Name); });
            Put(key, list.size() == 1 ? MCOrderedJson(list[0]) : std::move(list), true);
        }

        void WordOrNames(std::string_view key, const std::optional<int32_t>& word,
                         const std::vector<std::string>& names, MCWords words, size_t most)
        {
            if (word.has_value())
            {
                Put(key, WordAt(words, *word), true);
                return;
            }

            // In a list a name that is one of the words is a name still.
            if (names.size() == 1 && std::ranges::contains(words, Lower(names.front())))
            {
                Put(key, MCOrderedJson(names), true);
                return;
            }

            NameOrNames(key, names, most);
        }

        template <typename T, typename Describer>
        void OneOrList(std::string_view key, const std::vector<T>& values, size_t most, MCNeed, Describer&& describe)
        {
            if (values.size() == 1)
            {
                Put(key, Written(values.front(), describe), true);
                return;
            }

            List(key, values, most, describe);
        }

        void Options(std::string_view key, const std::vector<MCMapOptionValue>& options)
        {
            MCOrderedJson all = MCOrderedJson::object();

            for (const MCMapOptionValue& option : options)
            {
                if (const std::optional<MCMapOptionKey> known = MCMapOptionKeyNamed(option.Key); known.has_value())
                {
                    all[Lower(known->Label)] = option.Value;
                }
            }

            Put(key, std::move(all), !options.empty());
        }

        /// <summary>The object of <paramref name="value"/>, described by <paramref name="describe"/>.</summary>
        template <typename T, typename Describer> static MCOrderedJson Written(const T& value, Describer&& describe)
        {
            MCFieldWriter inside;
            describe(inside, value);
            return std::move(inside.Object);
        }

    private:
        static MCOrderedJson Json(const MCMapCell& cell) { return MCOrderedJson::array({cell.Col, cell.Row}); }

        /// <summary>A place's cell, with its shift where it has one.</summary>
        static MCOrderedJson PlaceJson(const MCEventThing& place)
        {
            MCOrderedJson cell = Json(*place.Cell);

            if (place.ShiftX != 0 || place.ShiftY != 0)
            {
                cell.push_back(place.ShiftX);
                cell.push_back(place.ShiftY);
            }

            return cell;
        }

        static MCOrderedJson CountsJson(const std::vector<MCNamedCount>& counts, const MCCountRange& range)
        {
            MCOrderedJson all = MCOrderedJson::object();

            for (const MCNamedCount& count : counts)
            {
                const auto word = std::ranges::find(range.Numbers, count.Count);
                all[count.Name] =
                    word != range.Numbers.end()
                        ? MCOrderedJson(WordAt(range.Words, static_cast<int32_t>(word - range.Numbers.begin())))
                        : MCOrderedJson(count.Count);
            }

            return all;
        }

        static std::string WordAt(MCWords words, int32_t place)
        {
            const auto at = static_cast<size_t>(place);
            return at < words.size() ? std::string(words[at]) : std::string();
        }

        void Put(std::string_view key, MCOrderedJson value, bool isSaid)
        {
            if (isSaid)
            {
                Object[std::string(key)] = std::move(value);
            }
        }
    };

    /// <summary>
    /// An enum's value read or written as one of its <paramref name="words"/>: the enum's own type on a reader's
    /// side and const on a writer's.
    /// </summary>
    template <typename TIo, typename TEnum>
    void DescribeKind(TIo& io, std::string_view key, TEnum& value, MCWords words, MCNeed need)
    {
        auto number = static_cast<int32_t>(value);
        io.Word(key, number, words, need);

        if constexpr (!std::is_const_v<TEnum>)
        {
            value = static_cast<TEnum>(number);
        }
    }

    /// <summary>
    /// Notes the names a mission's text uses that are nothing's, for the checks between its things once all are read.
    /// </summary>
    class MCNameChecks
    {
    public:
        explicit MCNameChecks(MCMissionReading& reading) : _reading(reading), _mission(reading.Mission) {}

    protected:
        void Note(std::string_view path, std::string what)
        {
            _reading.Mistakes.push_back({.At = _reading.PlaceOf(path), .What = std::move(what)});
        }

        /// <summary>Notes a <paramref name="name"/> at <paramref name="path"/> that is no <paramref name="kind"/>.</summary>
        template <typename T>
        void Known(std::string_view path, std::string_view name, const std::vector<T>& things, std::string_view kind)
        {
            if (name.empty() || std::ranges::contains(things, name, &T::Name))
            {
                return;
            }

            std::vector<std::string_view> names;
            std::ranges::transform(things, std::back_inserter(names), &T::Name);
            const std::optional<std::string_view> nearest = MCNearestWord(name, names);
            Note(path, std::format("no {} is named {}{}", kind, Quoted(name),
                                   nearest.has_value() ? std::format("; did you mean {}?", Quoted(*nearest)) : ""));
        }

        void Building(std::string_view path, std::string_view name)
        {
            Known(path, name, _mission.Buildings, "building");
        }

        void Unit(std::string_view path, std::string_view name) { Known(path, name, _mission.Units, "unit"); }

        /// <summary>A building's or a unit's name.</summary>
        void Thing(std::string_view path, std::string_view name)
        {
            if (name.empty() || _mission.FindBuilding(name).has_value() || _mission.FindUnit(name).has_value())
            {
                return;
            }

            std::vector<std::string_view> names;
            std::ranges::transform(_mission.Buildings, std::back_inserter(names), &MCMissionBuilding::Name);
            std::ranges::transform(_mission.Units, std::back_inserter(names), &MCMissionUnitSource::Name);
            const std::optional<std::string_view> nearest = MCNearestWord(name, names);
            Note(path, std::format("no building or unit is named {}{}", Quoted(name),
                                   nearest.has_value() ? std::format("; did you mean {}?", Quoted(*nearest)) : ""));
        }

        MCMissionReading& _reading;
        const MCMissionSource& _mission;
    };
}
