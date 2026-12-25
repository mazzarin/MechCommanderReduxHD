#include "mission/MCMissionSource.h"

#include "network/MCMapNeeds.h"
#include "platform/MCWindows1252.h"

#include <algorithm>
#include <format>
#include <numeric>
#include <set>
#include <span>
#include <utility>

namespace
{
    using MCWords = std::span<const std::string_view>;
    using MCNodeRef = MCOptionalRef<const MCJsonNode>;

    constexpr int32_t SecondsAMinute = 60;
    constexpr std::string_view FormatKey = "format";
    constexpr std::string_view KindKey = "kind";
    constexpr std::string_view OrdersKey = "orders";
    constexpr std::string_view TargetKey = "target";
    constexpr std::string_view ControlsKey = "controls";
    constexpr std::string_view TargetsKey = "targets";
    constexpr std::string_view BuildingsKey = "buildings";
    constexpr std::string_view UnitsKey = "units";
    constexpr std::string_view ObjectivesKey = "objectives";
    constexpr std::string_view NumberKey = "number";
    constexpr std::string_view TypeKey = "type";
    constexpr std::string_view WithdrawnKey = "withdrawn count";
    constexpr std::string_view WhoKey = "who";
    constexpr std::string_view ClearKey = "clear of enemies";
    constexpr std::string_view WithPrimariesKey = "lost once primaries are won";
    constexpr std::string_view ForceKey = "force";
    constexpr std::string_view SalvageKey = "salvage";
    constexpr std::string_view TimeLimitKey = "time limit";

    /// <summary>The degrees between two of an escort's sides, and in a whole turn (MCEscortDirection).</summary>
    constexpr int32_t DegreesASide = 45;
    constexpr int32_t WholeTurn = 360;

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

    std::string Quoted(std::string_view word)
    {
        return std::format("\"{}\"", word);
    }

    /// <summary>"a, b or c" of <paramref name="words"/>.</summary>
    std::string Listed(MCWords words)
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
    std::string Lower(std::string_view word)
    {
        std::string lower(word);
        std::ranges::transform(
            lower, lower.begin(), [](char letter)
            { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + ('a' - 'A')) : letter; });
        return lower;
    }

    /// <summary>The words of a mission's sides.</summary>
    MCWords SidesOf(MCMissionKind kind)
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
        MCFieldReader(std::string_view text, const MCJsonNode& node, std::string path, MCMissionReading& reading)
            : _text(text), _node(node), _path(std::move(path)), _reading(reading)
        {
        }

        /// <summary>The words down to here, for a mistake: "units, guard 1".</summary>
        void Mistake(size_t at, std::string_view what) const
        {
            std::string where = _path;
            std::ranges::replace(where, '/', ',');
            const std::string named = where.empty() ? std::string(what) : std::format("{}: {}", Spaced(where), what);
            _reading.Mistakes.push_back({.At = MCJsonText::PlaceOf(_text, at), .What = named});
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
                given.is_string() ? MCUnitEntryTimeOf(given.get<std::string>()) : std::nullopt;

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

        /// <summary>When a unit comes in: "3:00", or "never".</summary>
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
            else if (time.has_value())
            {
                value = *time;
            }
            else
            {
                Mistake(node->get().Start,
                        std::format("{} must be minutes and seconds, as \"3:00\", up to {}, or \"never\"", Quoted(key),
                                    Quoted(MCUnitEntryTimeText(MCUnitEntry::Latest))));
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
                if (item.Key.empty() || item.Key.size() > MCMissionLimit::Name)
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

            std::vector<std::string> keys;
            std::ranges::transform(MCMapOptionKeys, std::back_inserter(keys),
                                   [](const MCMapOptionKey& option) { return Lower(option.Label); });
            const std::vector<std::string_view> known(keys.begin(), keys.end());

            for (const MCJsonNode& item : node->get().Items)
            {
                const auto found = std::ranges::find(keys, Lower(item.Key));

                if (!node->get().Value.is_object() || found == keys.end())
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
            const std::optional<std::string_view> near = MCNearestWord(item.Key, known);
            Mistake(item.KeyStart,
                    near.has_value()
                        ? std::format("{} isn't known here; did you mean {}?", Quoted(item.Key), Quoted(*near))
                        : std::format("{} isn't known here; it may have {}", Quoted(item.Key), Listed(known)));
        }

        void NotePlace(std::string_view key, size_t at) const
        {
            _reading.Places.emplace(_path.empty() ? std::string(key) : std::format("{}/{}", _path, key),
                                    MCJsonText::PlaceOf(_text, at));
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
            MCFieldReader inside(_text, node, _path.empty() ? std::string(key) : std::format("{}/{}", _path, key),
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

            const std::optional<std::string_view> near = MCNearestWord(word, {words.begin(), words.end()});
            Mistake(node.Start, near.has_value() ? std::format("{} can't be {}; did you mean {}?", Quoted(key),
                                                               node.Value.dump(), Quoted(*near))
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

        std::string_view _text;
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
            Put(key, value == MCUnitEntry::OutOfPlay ? std::string(MCMissionWords::Never) : MCUnitEntryTimeText(value),
                value != MCUnitEntry::InPlay);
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
            return std::string(words[static_cast<size_t>(place)]);
        }

        void Put(std::string_view key, MCOrderedJson value, bool isSaid)
        {
            if (isSaid)
            {
                Object[std::string(key)] = std::move(value);
            }
        }
    };

    // The description of each structure, read and written alike: TIo is a reader with the structure to fill, or a
    // writer with the one to write.

    constexpr std::string_view BriefingKey = "briefing";

    constexpr auto DescribeBriefing = [](auto& io, auto& briefing)
    {
        io.Text("dispatch", briefing.Dispatch, MCNeed::May, MCMissionLimit::Briefing);
        io.Text("fire support", briefing.FireSupport, MCNeed::May, MCMissionLimit::Briefing);
        io.Text("tactical notice", briefing.TacticalNotice, MCNeed::May, MCMissionLimit::Briefing);
        io.Text("closing", briefing.Closing, MCNeed::May, MCMissionLimit::Briefing);
    };

    template <typename TIo, typename T> void DescribeTeam(TIo& io, T& team, MCMissionKind kind)
    {
        const bool solo = kind == MCMissionKind::Solo;
        const MCMissionTeam start;
        io.Number("resource points", team.ResourcePoints, 0, MCMissionLimit::ResourcePoints, start.ResourcePoints);
        io.Number("drop weight", team.DropWeight, MCMissionLimit::DropWeightLeast,
                  solo ? MCMissionLimit::DropWeightSolo : MCMissionLimit::DropWeightMatch, start.DropWeight);
        io.Number("small artillery", team.SmallArtillery, 0, MCMissionLimit::Strikes);
        io.Number("large artillery", team.LargeArtillery, 0, MCMissionLimit::Strikes);
        io.Number("sensor probes", team.SensorProbes, 0, MCMissionLimit::Strikes);

        if (solo)
        {
            io.Number("camera drones", team.CameraDrones, 0, MCMissionLimit::Strikes);
            return;
        }

        io.Thing(BriefingKey, team.Briefing,
                 [](auto& inside, auto& briefing)
                 {
                     inside.Text("title", briefing.Title, MCMissionLimit::Title);
                     DescribeBriefing(inside, briefing);
                 });
    }

    template <typename TIo, typename T> void DescribeBuilding(TIo& io, T& building, MCMissionKind kind)
    {
        io.Text("type", building.Type, MCNeed::Must, MCMissionLimit::Name);
        io.Cell("at", building.At);
        io.Word("side", building.Side, SidesOf(kind));
        // As many as there are buildings: only the map says which it can.
        io.Names(ControlsKey, building.Controls, SIZE_MAX);

        // A match gives nothing for one, and shows none.
        if (kind == MCMissionKind::Solo)
        {
            io.Counts(SalvageKey, building.Salvage, MCCountRange{.Least = 1, .Most = MCMissionLimit::Salvage});
        }
    }

    /// <summary>What a kind of orders goes to or keeps to.</summary>
    constexpr bool OrderMoves(MCUnitOrder order)
    {
        return order == MCUnitOrder::GoTo || order == MCUnitOrder::PatrolLoop || order == MCUnitOrder::PatrolLinear ||
               order == MCUnitOrder::DestroyStructure || order == MCUnitOrder::DestroyUnit;
    }

    constexpr bool OrderHasPath(MCUnitOrder order)
    {
        return order == MCUnitOrder::GoTo || order == MCUnitOrder::PatrolLoop || order == MCUnitOrder::PatrolLinear;
    }

    constexpr bool OrderHasUnit(MCUnitOrder order)
    {
        return order == MCUnitOrder::DestroyUnit || order == MCUnitOrder::Escort;
    }

    constexpr bool OrderHasBuilding(MCUnitOrder order)
    {
        return order == MCUnitOrder::Guard || order == MCUnitOrder::DestroyStructure;
    }

    constexpr bool OrderIsPatrol(MCUnitOrder order)
    {
        return order == MCUnitOrder::PatrolLoop || order == MCUnitOrder::PatrolLinear;
    }

    /// <summary>Whether a kind of orders has the unit fight, and so an engage radius, a tactic and a speed.</summary>
    constexpr bool OrderFights(MCUnitOrder order)
    {
        return order != MCUnitOrder::None && order != MCUnitOrder::Withdraw && order != MCUnitOrder::StartOver;
    }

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

    constexpr std::string_view UntilKey = "until";
    constexpr std::string_view DestroyedKey = "destroyed";
    constexpr std::string_view CapturedKey = "captured";

    constexpr auto DescribeOrderEnd = [](auto& io, auto& end)
    {
        io.Number("seconds", end.Seconds, 1, MCMissionLimit::DelaySeconds);
        io.Flag("hit", end.Hit);
        io.Number("enemy within", end.EnemyWithin, 1, MCMissionLimit::EngageMost);
        io.Number("damaged to", end.DamagedTo, 1, MCMissionLimit::Percent);
        io.Text(DestroyedKey, end.Destroyed, MCNeed::May, MCMissionLimit::Name);
        io.Text(CapturedKey, end.Captured, MCNeed::May, MCMissionLimit::Name);
    };

    constexpr auto DescribeOrders = [](auto& io, auto& orders)
    {
        DescribeKind(io, "do", orders.Do, MCMissionWords::Orders, MCNeed::Must);

        if (orders.Do == MCUnitOrder::StartOver)
        {
            return;
        }

        io.Thing(UntilKey, orders.Until, DescribeOrderEnd);

        if (!OrderFights(orders.Do))
        {
            return;
        }

        if (OrderIsPatrol(orders.Do))
        {
            io.Number("rounds", orders.Rounds, 0, MCMissionLimit::Rounds);
        }

        if (OrderHasPath(orders.Do))
        {
            io.Cells("path", orders.Path, MCMissionLimit::Path);
        }

        if (OrderHasUnit(orders.Do) || OrderHasBuilding(orders.Do))
        {
            io.Text(TargetKey, orders.Target, MCNeed::May, MCMissionLimit::Name);
        }

        if (orders.Do == MCUnitOrder::DestroyStructure)
        {
            io.Cell("wall", orders.Wall);
        }

        if (orders.Do == MCUnitOrder::Escort)
        {
            io.Word("direction", orders.Direction, MCMissionWords::Directions, MCNeed::May);
        }

        constexpr int32_t EngageStart = MCMissionLimit::EngageRadii[1];
        io.WordOrNumber("engage", orders.Engage, MCMissionWords::Engages, MCMissionLimit::EngageRadii,
                        MCMissionLimit::EngageMost, EngageStart);
        io.Word("tactic", orders.Tactic, MCMissionWords::Tactics, MCNeed::May);
        int32_t speed = orders.Run ? 1 : 0;
        io.Word("speed", speed, MCMissionWords::Speeds, MCNeed::May);

        if constexpr (!std::is_const_v<std::remove_reference_t<decltype(orders)>>)
        {
            orders.Run = speed != 0;
        }

        if (OrderMoves(orders.Do) || orders.Do == MCUnitOrder::Escort)
        {
            io.Flag("move and fire", orders.MoveAndFire);
        }

        if (OrderMoves(orders.Do))
        {
            io.Number("delay", orders.Delay, 0, MCMissionLimit::DelaySeconds);
        }
    };

    constexpr std::string_view EquipmentKey = "equipment";
    constexpr std::string_view PartsKey = "parts";
    constexpr std::string_view PilotsKey = "pilots";
    /// <summary>How many of a weapon a unit has: 0 also takes its variant's sensor, ECM or probe off it.</summary>
    constexpr MCCountRange EquipmentRange{.Most = MCForceLimit::Weapons};
    constexpr MCCountRange ForceRange{.Least = 1, .Most = MCForceLimit::Copies};
    constexpr std::array<std::string_view, 2> ShopWords = {"none", "no limit"};
    constexpr std::array<int32_t, 2> ShopNumbers = {MCShopCount::None, MCShopCount::NoLimit};
    constexpr MCCountRange ShopRange{
        .Least = 1, .Most = MCForceLimit::Copies, .Words = ShopWords, .Numbers = ShopNumbers};
    /// <summary>A shop has one of each pilot, or none.</summary>
    constexpr std::array<std::string_view, 2> ShopPilotWords = {"for sale", "none"};
    constexpr std::array<int32_t, 2> ShopPilotNumbers = {1, MCShopCount::None};
    constexpr MCCountRange ShopPilotRange{.Least = 1, .Most = 0, .Words = ShopPilotWords, .Numbers = ShopPilotNumbers};

    constexpr auto DescribeForceUnit = [](auto& io, auto& unit)
    {
        io.Text("type", unit.Type, MCNeed::Must, MCMissionLimit::Name);
        io.Number("number", unit.Number, 1, MCForceLimit::Owned, 1);
        io.Counts(EquipmentKey, unit.Equipment, EquipmentRange);
    };

    constexpr auto DescribeForce = [](auto& io, auto& force)
    {
        io.List(UnitsKey, force.Units, static_cast<size_t>(MCForceLimit::Owned), DescribeForceUnit);
        // As many as there are: only the game's files say which.
        io.Names(PilotsKey, force.Pilots, SIZE_MAX);
        io.Counts(PartsKey, force.Parts, ForceRange);
    };

    constexpr auto DescribeShop = [](auto& io, auto& shop)
    {
        io.Word("starts with", shop.Start, MCShopStarts);
        io.Counts(UnitsKey, shop.Units, ShopRange);
        io.Counts(PartsKey, shop.Parts, ShopRange);
        io.Counts(PilotsKey, shop.Pilots, ShopPilotRange);
    };

    template <typename TIo, typename T> void DescribeUnit(TIo& io, T& unit, MCMissionKind kind)
    {
        io.Text("type", unit.Type, MCNeed::Must, MCMissionLimit::Name);
        io.Cell("at", unit.At);
        io.Word("side", unit.Side, SidesOf(kind), MCNeed::Must);
        io.Word("facing", unit.Facing, MCMissionWords::Facings, MCNeed::May);
        io.Word("pilot", unit.Pilot, MCMissionWords::Pilots);
        io.Word("color", unit.Color, MCMissionWords::Colors);
        io.Counts(EquipmentKey, unit.Equipment, EquipmentRange);
        io.Entry("comes in at", unit.Entry);
        // Attack from where it stands is what a unit without orders does, and what a new one has.
        const bool isAlone = unit.Then.empty();
        io.OneOrMore(OrdersKey, unit.Orders, unit.Then, MCMissionLimit::Orders,
                     [isAlone](auto& inside, auto& orders)
                     {
                         if constexpr (std::is_const_v<std::remove_reference_t<decltype(orders)>>)
                         {
                             if (isAlone && orders == MCMissionOrders{})
                             {
                                 return;
                             }
                         }

                         DescribeOrders(inside, orders);
                     });
    }

    constexpr bool ObjectiveHasUnits(MCObjectiveKind kind)
    {
        return kind == MCObjectiveKind::DestroyUnits || kind == MCObjectiveKind::GuardUnits ||
               kind == MCObjectiveKind::CaptureUnits;
    }

    constexpr bool ObjectiveHasBuildings(MCObjectiveKind kind)
    {
        return kind == MCObjectiveKind::DestroyBuildings || kind == MCObjectiveKind::GuardBuildings ||
               kind == MCObjectiveKind::CaptureBuildings || kind == MCObjectiveKind::HoldBuildings;
    }

    constexpr bool ObjectiveHasTargets(MCObjectiveKind kind)
    {
        return ObjectiveHasUnits(kind) || ObjectiveHasBuildings(kind);
    }

    /// <summary>Whether the kind may be about a type of unit: so many of the enemies, or of a force.</summary>
    constexpr bool ObjectiveHasType(MCObjectiveKind kind)
    {
        return kind == MCObjectiveKind::DestroyEnemies || kind == MCObjectiveKind::GuardForce;
    }

    constexpr bool ObjectiveHasNumber(MCObjectiveKind kind)
    {
        return ObjectiveHasTargets(kind) || ObjectiveHasType(kind) || kind == MCObjectiveKind::KeepEnemies;
    }

    /// <summary>
    /// Whether units that withdrew may count: of a force, whose count the game's scripts have. One unit's own status
    /// doesn't say it has left.
    /// </summary>
    constexpr bool ObjectiveMayCountWithdrawn(MCObjectiveKind kind)
    {
        return kind == MCObjectiveKind::DestroyAll || ObjectiveHasType(kind);
    }

    /// <summary>The area an objective moves to, and who must be in it.</summary>
    constexpr auto DescribeArea = [](auto& io, auto& objective)
    {
        constexpr int32_t RadiusStart = 75;
        io.Cell("at", objective.At);
        io.Number("radius", objective.Radius, 1, MCMissionLimit::AreaRadius, RadiusStart);
        io.Flag("enemies allowed", objective.SaysEnemiesAllowed);

        if (!objective.SaysEnemiesAllowed)
        {
            io.Word(WhoKey, objective.Who, MCMissionWords::Movers, MCNeed::May);
            io.Flag(ClearKey, objective.ClearOfEnemies);
        }
        else if constexpr (!std::is_const_v<std::remove_reference_t<decltype(objective)>>)
        {
            objective.Who = MCObjectiveMover::AllUnits;
            objective.ClearOfEnemies = true;
        }
    };

    constexpr auto DescribeObjective = [](auto& io, auto& objective)
    {
        DescribeKind(io, "do", objective.Do, MCMissionWords::Objectives, MCNeed::Must);
        io.Text("description", objective.Description, MCNeed::May, MCMissionLimit::Objective);

        if (ObjectiveHasTargets(objective.Do))
        {
            io.Names(TargetsKey, objective.Targets, MCMissionLimit::Targets);
        }

        if (objective.Do == MCObjectiveKind::GuardForce)
        {
            io.Word(ForceKey, objective.Force, MCMissionWords::Forces, MCNeed::May);
        }

        if (ObjectiveHasNumber(objective.Do))
        {
            io.Number(NumberKey, objective.Number, 1, MCMissionLimit::ForceUnits);
        }

        if (ObjectiveHasType(objective.Do))
        {
            io.Text(TypeKey, objective.Type, MCNeed::May, MCMissionLimit::Name);
        }

        if (ObjectiveMayCountWithdrawn(objective.Do))
        {
            io.Flag(WithdrawnKey, objective.WithdrawnCount);
        }

        if (objective.Do == MCObjectiveKind::MoveToArea)
        {
            DescribeArea(io, objective);
        }

        io.Minutes(TimeLimitKey, objective.TimeLimit, MCMissionLimit::ObjectiveMinutesLeast,
                   MCMissionLimit::TimeLimitMinutes);
        io.Number("reward", objective.Reward, 0, MCMissionLimit::ResourcePoints);
        io.Flag("primary", objective.Primary, true);
        io.Flag(WithPrimariesKey, objective.EndsWithPrimaries);
        io.Flag("marker", objective.Marker);
        io.Flag("complete previous", objective.AfterPrevious);
    };

    constexpr auto DescribeMission = [](auto& io, auto& mission)
    {
        const MCMissionKind kind = mission.Kind;
        const bool match = kind == MCMissionKind::Match;
        const auto team = [kind](auto& inside, auto& value) { DescribeTeam(inside, value, kind); };
        io.Text("title", mission.Title, MCNeed::May, MCMissionLimit::Title);

        if (match)
        {
            io.Text("description", mission.Description, MCNeed::May, MCMissionLimit::Description);
        }
        else
        {
            io.Thing(BriefingKey, mission.Teams[0].Briefing, DescribeBriefing);
        }

        io.Word("time of day", mission.TimeOfDay, MCMissionWords::TimesOfDay, MCNeed::May);
        io.Word("weather", mission.Weather, MCMissionWords::Weathers, MCNeed::May);
        io.Minutes(TimeLimitKey, mission.TimeLimit, MCMissionLimit::TimeLimitMinutesLeast,
                   MCMissionLimit::TimeLimitMinutes);

        // A match's two teams, a member each; a solo mission's player alone.
        const auto teams = [&](std::string_view key, auto& values, auto&& describe)
        {
            io.Thing(key, values,
                     [&](auto& inside, auto& both)
                     {
                         for (size_t i = 0; i < both.size(); i++)
                         {
                             describe(inside, MCMissionWords::Teams[i], both[i]);
                         }
                     });
        };

        if (match)
        {
            teams("teams", mission.Teams,
                  [&](auto& inside, std::string_view key, auto& value) { inside.Thing(key, value, team); });
            io.Thing("third side", mission,
                     [](auto& inside, auto& value)
                     {
                         inside.Text("name", value.ThirdSide, MCNeed::May, MCThirdSideNameMost,
                                     MCMissionSource{}.ThirdSide);
                         inside.Word("fights", value.ThirdSideFights, MCMissionWords::ThirdSideFights, MCNeed::May);
                     });
            io.Options("match options", mission.MatchOptions);
            teams("drop zones", mission.DropZones, [](auto& inside, std::string_view key, auto& value)
                  { inside.Cells(key, value, MCMissionLimit::DropZones); });
        }
        else
        {
            io.Word("technology base", mission.TechnologyBase, MCMissionWords::TechnologyBases, MCNeed::May);
            io.Thing("settings", mission.Teams[0], team);
            io.Thing(ForceKey, mission.Force, DescribeForce);
            io.Thing("shop", mission.Shop, DescribeShop);
            io.Cells("drop zones", mission.DropZones[0], MCMissionLimit::DropZones);
        }

        io.Named(BuildingsKey, mission.Buildings,
                 [kind](auto& inside, auto& value) { DescribeBuilding(inside, value, kind); });
        io.Named(UnitsKey, mission.Units, [kind](auto& inside, auto& value) { DescribeUnit(inside, value, kind); });

        if (match)
        {
            teams(ObjectivesKey, mission.Objectives, [](auto& inside, std::string_view key, auto& value)
                  { inside.List(key, value, MCMissionLimit::Objectives, DescribeObjective); });
        }
        else
        {
            io.List(ObjectivesKey, mission.Objectives[0], MCMissionLimit::Objectives, DescribeObjective);
        }

        io.Cells("markers", mission.Markers, MCMissionLimit::Markers);
    };

    /// <summary>
    /// The checks between a text's things, once all are read: a name is one thing's, a name used is something's, and
    /// orders and objectives have what they're about.
    /// </summary>
    class MCMissionChecks
    {
    public:
        explicit MCMissionChecks(MCMissionReading& reading) : _reading(reading), _mission(reading.Mission) {}

        void Run()
        {
            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                const std::string path = std::format("{}/{}", BuildingsKey, building.Name);

                if (_mission.FindUnit(building.Name).has_value())
                {
                    Note(path, std::format("a building and a unit are both named {}", Quoted(building.Name)));
                }

                for (size_t i = 0; i < building.Controls.size(); i++)
                {
                    const std::string at = std::format("{}/{}/{}", path, ControlsKey, i);

                    if (building.Controls[i] == building.Name)
                    {
                        Note(at, std::format("{} can't control itself", Quoted(building.Name)));
                    }
                    else
                    {
                        Building(at, building.Controls[i]);
                    }
                }
            }

            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                AllOrders(unit);
            }

            const bool match = _mission.Kind == MCMissionKind::Match;

            if (match && _mission.Teams[0].Briefing.Title.has_value())
            {
                Note("teams/team 1/briefing/title", "team 1's title is the mission's own \"title\"");
            }

            if (match && MCThirdSideNameOf(_mission.ThirdSide) != _mission.ThirdSide)
            {
                Note("third side/name", "third side: \"name\" can't be empty, or have a \" in it or a space at an end");
            }

            const int32_t owned =
                std::accumulate(_mission.Force.Units.begin(), _mission.Force.Units.end(), 0,
                                [](int32_t sum, const MCStartingUnit& unit) { return sum + unit.Number; });

            if (owned > MCForceLimit::Owned)
            {
                Note(std::format("{}/{}", ForceKey, UnitsKey),
                     std::format("force: it has {} units, and a player may own {}", owned, MCForceLimit::Owned));
            }

            // The game's list holds the teams' together.
            if (const size_t team1 = _mission.Objectives[0].size(), team2 = _mission.Objectives[1].size();
                team1 + team2 > MCMissionLimit::Objectives)
            {
                Note(ObjectivesKey, std::format("a match takes {} objectives: team 1 has {} and team 2 has {}",
                                                MCMissionLimit::Objectives, team1, team2));
            }

            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                for (size_t i = 0; i < _mission.Objectives[team].size(); i++)
                {
                    const std::string inTeam = match ? std::format("/{}", MCMissionWords::Teams[team]) : "";
                    Objective(std::format("{}{}/{}", ObjectivesKey, inTeam, i + 1), _mission.Objectives[team], i);
                }
            }
        }

    private:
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
            const std::optional<std::string_view> near = MCNearestWord(name, names);
            Note(path, std::format("no {} is named {}{}", kind, Quoted(name),
                                   near.has_value() ? std::format("; did you mean {}?", Quoted(*near)) : ""));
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
            const std::optional<std::string_view> near = MCNearestWord(name, names);
            Note(path, std::format("no building or unit is named {}{}", Quoted(name),
                                   near.has_value() ? std::format("; did you mean {}?", Quoted(*near)) : ""));
        }

        void AllOrders(const MCMissionUnitSource& unit)
        {
            const std::string path = std::format("{}/{}/{}", UnitsKey, unit.Name, OrdersKey);

            if (unit.Side == MCMapSide::Neutral)
            {
                Note(std::format("{}/{}/side", UnitsKey, unit.Name),
                     std::format("{}: a unit has a side, not \"neutral\"", unit.Name));
            }

            if (unit.Then.empty())
            {
                Orders(unit, unit.Orders, path, 0);
                return;
            }

            const size_t last = unit.Then.size();

            for (size_t i = 0; i <= last; i++)
            {
                const MCMissionOrders& orders = i == 0 ? unit.Orders : unit.Then[i - 1];
                const std::string at = std::format("{}/{}", path, i + 1);
                Orders(unit, orders, at, i);

                if (i < last && !orders.Ends())
                {
                    Note(at, std::format("{}: {} never ends, so the orders after it are never done; give it an {}",
                                         unit.Name, Quoted(MCMissionWords::Orders[static_cast<size_t>(orders.Do)]),
                                         Quoted(UntilKey)));
                }
            }
        }

        void Orders(const MCMissionUnitSource& unit, const MCMissionOrders& orders, const std::string& path,
                    size_t place)
        {
            const std::string target = std::format("{}/{}", path, TargetKey);
            const std::string_view word = MCMissionWords::Orders[static_cast<size_t>(orders.Do)];

            if (orders.Do == MCUnitOrder::StartOver && place == 0)
            {
                Note(path, std::format("{}: {} needs orders before it to start again", unit.Name, Quoted(word)));
            }

            const std::string until = std::format("{}/{}", path, UntilKey);
            Thing(std::format("{}/{}", until, DestroyedKey), orders.Until.Destroyed);
            Thing(std::format("{}/{}", until, CapturedKey), orders.Until.Captured);

            if (orders.Until.Destroyed == unit.Name || orders.Until.Captured == unit.Name)
            {
                Note(until, std::format("{}: a unit's orders can't wait for its own end", unit.Name));
            }

            if (_reading.Places.contains(until) && orders.Until == MCOrderEnd{})
            {
                Note(until, std::format("{}: {} says nothing to wait for", unit.Name, Quoted(UntilKey)));
            }

            if (OrderHasPath(orders.Do) && orders.Path.empty())
            {
                Note(path, std::format("{}: {} needs a \"path\"", unit.Name, Quoted(word)));
            }

            if (orders.Target == unit.Name)
            {
                Note(target, std::format("{}: a unit can't be its own target", unit.Name));
            }
            else if (OrderHasUnit(orders.Do))
            {
                Unit(target, orders.Target);
            }
            else if (OrderHasBuilding(orders.Do))
            {
                Building(target, orders.Target);
            }

            if (orders.Wall.has_value() && !orders.Target.empty())
            {
                Note(path, std::format("{}: a \"target\" and a \"wall\" can't both be given", unit.Name));
            }
        }

        void Objective(const std::string& path, const std::vector<MCMissionObjective>& objectives, size_t place)
        {
            const MCMissionObjective& objective = objectives[place];
            const std::string_view word = MCMissionWords::Objectives[static_cast<size_t>(objective.Do)];
            const bool units = ObjectiveHasUnits(objective.Do);

            if ((units || ObjectiveHasBuildings(objective.Do)) && objective.Targets.empty())
            {
                Note(path, std::format("{} needs {}", Quoted(word), Quoted(TargetsKey)));
            }

            for (size_t i = 0; i < objective.Targets.size(); i++)
            {
                const std::string at = std::format("{}/{}/{}", path, TargetsKey, i);
                units ? Unit(at, objective.Targets[i]) : Building(at, objective.Targets[i]);
            }

            if (objective.Do == MCObjectiveKind::MoveToArea && !objective.At.has_value())
            {
                Note(path, std::format("{} needs \"at\"", Quoted(word)));
            }

            if (objective.AfterPrevious && place == 0)
            {
                Note(path, "the first objective has none before it to complete");
            }

            ObjectiveNumber(path, objective);

            if (objective.ClearOfEnemies && objective.Who == MCObjectiveMover::OneUnit)
            {
                Note(std::format("{}/{}", path, ClearKey),
                     std::format("{} needs {} {} or {}", Quoted(ClearKey), Quoted(WhoKey),
                                 Quoted(MCMissionWords::Movers[MCObjectiveMover::AllUnits]),
                                 Quoted(MCMissionWords::Movers[MCObjectiveMover::AllAllies])));
            }

            if (_mission.TimeLimit > 0 && objective.TimeLimit > _mission.TimeLimit)
            {
                Note(std::format("{}/{}", path, TimeLimitKey),
                     std::format("{}: its time limit is longer than the mission's", Quoted(word)));
            }

            if (objective.EndsWithPrimaries &&
                (objective.Primary || std::ranges::none_of(objectives, &MCMissionObjective::Primary)))
            {
                Note(std::format("{}/{}", path, WithPrimariesKey),
                     std::format("{} is for an objective that isn't primary, with one that is",
                                 Quoted(WithPrimariesKey)));
            }

            if (_mission.Kind == MCMissionKind::Match)
            {
                ObjectiveInMatch(path, objective);
            }
        }

        /// <summary>The number an objective gives, against how many there are.</summary>
        void ObjectiveNumber(const std::string& path, const MCMissionObjective& objective)
        {
            const std::string_view word = MCMissionWords::Objectives[static_cast<size_t>(objective.Do)];
            const std::string at = std::format("{}/{}", path, NumberKey);

            if (objective.Do == MCObjectiveKind::DestroyEnemies && objective.Number == 0 && objective.Type.empty())
            {
                Note(path, std::format("{} needs {} or {}; for every one there is {}", Quoted(word), Quoted(NumberKey),
                                       Quoted(TypeKey), Quoted(MCMissionWords::Objectives.front())));
            }

            if (objective.WithdrawnCount && !objective.Type.empty())
            {
                Note(std::format("{}/{}", path, WithdrawnKey),
                     std::format("{} doesn't go with {}", Quoted(WithdrawnKey), Quoted(TypeKey)));
            }

            if (ObjectiveHasTargets(objective.Do))
            {
                if (objective.Number > static_cast<int32_t>(objective.Targets.size()))
                {
                    Note(at, std::format("{}: {} is {}, and it has {} {}", Quoted(word), Quoted(NumberKey),
                                         objective.Number, objective.Targets.size(), Quoted(TargetsKey)));
                }

                return;
            }

            // A match's players bring units of their own, and a solo mission's its player's force.
            const bool ofEnemies = objective.Do == MCObjectiveKind::DestroyEnemies ||
                                   objective.Do == MCObjectiveKind::KeepEnemies ||
                                   objective.Force == MCObjectiveForce::Enemies;
            const bool ofAllies =
                objective.Do == MCObjectiveKind::GuardForce && objective.Force == MCObjectiveForce::Allies;

            if (_mission.Kind == MCMissionKind::Match || !ObjectiveHasNumber(objective.Do) || (!ofEnemies && !ofAllies))
            {
                return;
            }

            const int32_t side = ofAllies ? MCMapSide::Team1 : MCMapSide::Team2;
            const auto there =
                static_cast<int32_t>(std::ranges::count(_mission.Units, side, &MCMissionUnitSource::Side));

            if (std::max(objective.Number, 1) > there)
            {
                Note(objective.Number > 0 ? at : path,
                     std::format("{}: there are {} {} units", Quoted(word), there,
                                 MCMissionWords::SoloSides[static_cast<size_t>(side)]));
            }
        }

        /// <summary>What only a solo mission has: allies, and units of types the map maker knows.</summary>
        void ObjectiveInMatch(const std::string& path, const MCMissionObjective& objective)
        {
            if (objective.Do == MCObjectiveKind::GuardForce && objective.Force == MCObjectiveForce::Allies)
            {
                Note(std::format("{}/{}", path, ForceKey), "a match has no allies: a unit's side is one of its teams");
            }

            if (objective.Do == MCObjectiveKind::MoveToArea && objective.Who == MCObjectiveMover::AllAllies)
            {
                Note(std::format("{}/{}", path, WhoKey), "a match has no allies: a unit's side is one of its teams");
            }

            if (!objective.Type.empty())
            {
                Note(std::format("{}/{}", path, TypeKey),
                     std::format("a match's players choose their units, so {} is a solo mission's; name the map's own "
                                 "in {}",
                                 Quoted(TypeKey), Quoted(TargetsKey)));
            }
        }

        MCMissionReading& _reading;
        const MCMissionSource& _mission;
    };

    /// <summary>
    /// The letters to change, add, take out or swap with the next to make <paramref name="b"/> of <paramref name="a"/>.
    /// </summary>
    size_t Distance(std::string_view a, std::string_view b)
    {
        // The rows for the letters of a up to the last, the one before it and this one.
        std::vector<size_t> twoBack(b.size() + 1);
        std::vector<size_t> oneBack(b.size() + 1);
        std::vector<size_t> row(b.size() + 1);
        std::iota(row.begin(), row.end(), size_t{0});

        for (size_t i = 0; i < a.size(); i++)
        {
            std::swap(twoBack, oneBack);
            std::swap(oneBack, row);
            row[0] = i + 1;

            for (size_t j = 0; j < b.size(); j++)
            {
                row[j + 1] = std::min({oneBack[j] + (a[i] == b[j] ? 0 : 1), row[j] + 1, oneBack[j + 1] + 1});

                if (i > 0 && j > 0 && a[i] == b[j - 1] && a[i - 1] == b[j])
                {
                    row[j + 1] = std::min(row[j + 1], twoBack[j - 1] + 1);
                }
            }
        }

        return row.back();
    }

    MCOrderedJson JsonOf(const MCMissionSource& mission)
    {
        MCFieldWriter writer;
        writer.Object[std::string(FormatKey)] = MCMissionFormat;
        writer.Object[std::string(KindKey)] = MCMissionWords::Kinds[static_cast<size_t>(mission.Kind)];
        DescribeMission(writer, mission);
        return std::move(writer.Object);
    }

    /// <summary>
    /// <paramref name="mission"/> with its areas said as <paramref name="before"/>, the text it goes into, says them: an
    /// area to keep clear is "enemies allowed" in a text of before (EB-173), until something of it changes.
    /// </summary>
    MCMissionSource InOldWords(MCMissionSource mission, const MCMissionSource& before)
    {
        for (size_t team = 0; team < mission.Objectives.size(); team++)
        {
            const size_t both = std::min(mission.Objectives[team].size(), before.Objectives[team].size());

            for (size_t i = 0; i < both; i++)
            {
                MCMissionObjective& objective = mission.Objectives[team][i];
                objective.SaysEnemiesAllowed = before.Objectives[team][i].SaysEnemiesAllowed &&
                                               objective.Do == MCObjectiveKind::MoveToArea &&
                                               objective.Who == MCObjectiveMover::AllUnits && objective.ClearOfEnemies;
            }
        }

        return mission;
    }
}

int32_t MCEscortDirection::Of(int32_t degrees)
{
    // The game's degrees go on by the unit's left, the names by its right.
    const int32_t byRight = (DegreesASide / 2 - degrees % WholeTurn + WholeTurn) % WholeTurn;
    return byRight / DegreesASide;
}

int32_t MCEscortDirection::Degrees(int32_t direction)
{
    return (WholeTurn - direction * DegreesASide) % WholeTurn;
}

bool MCMissionOrders::Ends() const
{
    if (Until != MCOrderEnd{})
    {
        return true;
    }

    switch (Do)
    {
        case MCUnitOrder::PatrolLoop:
        case MCUnitOrder::PatrolLinear:
            return Rounds > 0;
        case MCUnitOrder::Guard:
        case MCUnitOrder::GoTo:
        case MCUnitOrder::DestroyStructure:
        case MCUnitOrder::DestroyUnit:
        case MCUnitOrder::Ambush:
        case MCUnitOrder::Escort:
            return true;
        case MCUnitOrder::Attack:
        case MCUnitOrder::Sentry:
        case MCUnitOrder::None:
        case MCUnitOrder::Withdraw:
        case MCUnitOrder::StartOver:
            return false;
    }

    return false;
}

MCOptionalRef<const MCMissionBuilding> MCMissionSource::FindBuilding(std::string_view name) const
{
    const auto found = std::ranges::find(Buildings, name, &MCMissionBuilding::Name);
    return found != Buildings.end() ? MCOptionalRef<const MCMissionBuilding>(*found) : std::nullopt;
}

MCOptionalRef<const MCMissionUnitSource> MCMissionSource::FindUnit(std::string_view name) const
{
    const auto found = std::ranges::find(Units, name, &MCMissionUnitSource::Name);
    return found != Units.end() ? MCOptionalRef<const MCMissionUnitSource>(*found) : std::nullopt;
}

MCTextPlace MCMissionReading::PlaceOf(std::string_view path) const
{
    while (!path.empty())
    {
        if (const auto found = Places.find(path); found != Places.end())
        {
            return found->second;
        }

        const size_t up = path.rfind('/');
        path = path.substr(0, up == std::string_view::npos ? 0 : up);
    }

    return {};
}

MCMissionReading MCReadMission(std::string_view text)
{
    MCMissionReading reading;
    const std::expected<MCJsonNode, MCTextMistake> read = MCJsonText::Read(text);

    if (!read.has_value())
    {
        reading.Mistakes.push_back(read.error());
        return reading;
    }

    MCFieldReader reader(text, *read, "", reading);

    if (!read->Value.is_object())
    {
        reader.Mistake(read->Start, "a mission must be { ... }");
        return reading;
    }

    int32_t format = 0;
    reader.Number(FormatKey, format, 1, INT32_MAX);

    if (format > MCMissionFormat)
    {
        reader.Mistake(read->Find(FormatKey)->get().Start, "this mission is from a later Redux HD: update to open it");
        return reading;
    }

    if (!read->Find(FormatKey).has_value())
    {
        reader.Mistake(read->Start, std::format("{} is missing: write {}: {}", Quoted(FormatKey), Quoted(FormatKey),
                                                MCMissionFormat));
    }

    DescribeKind(reader, KindKey, reading.Mission.Kind, MCMissionWords::Kinds, MCNeed::Must);
    DescribeMission(reader, reading.Mission);
    reader.Done();
    MCMissionChecks(reading).Run();
    std::ranges::stable_sort(reading.Mistakes, {}, [](const MCTextMistake& mistake)
                             { return std::pair(mistake.At.Line, mistake.At.Column); });
    return reading;
}

std::string MCMissionText(const MCMissionSource& mission, std::string_view old)
{
    if (const MCMissionReading before = MCReadMission(old); before.Mistakes.empty())
    {
        return MCJsonText::Changed(old, JsonOf(before.Mission), JsonOf(InOldWords(mission, before.Mission)));
    }

    return MCJsonText::Written(JsonOf(mission));
}

std::optional<std::string_view> MCNearestWord(std::string_view typed, const std::vector<std::string_view>& words)
{
    // A third of its letters may be wrong: "sentyr" is sentry, "hold" is nothing.
    constexpr size_t LettersAWrong = 3;
    const std::string lower = Lower(typed);
    std::optional<std::string_view> nearest;
    size_t least = std::max<size_t>(typed.size() / LettersAWrong, 1) + 1;

    for (const std::string_view word : words)
    {
        if (const size_t distance = Distance(lower, Lower(word)); distance < least)
        {
            least = distance;
            nearest = word;
        }
    }

    return nearest;
}
