#include "stdafx.h"
#include "MapEditList.h"

#include <format>

namespace
{
    /// <summary>The most changes in a list, and places on a path.</summary>
    constexpr size_t EDITS_MOST = 1000;
    constexpr size_t PATH_MOST = 256;
    /// <summary>The most mistakes listed: past them, a text isn't a list of changes at all.</summary>
    constexpr size_t MISTAKES_MOST = 100;
    constexpr size_t CELL_NUMBERS = 2;
    constexpr size_t AREA_NUMBERS = 4;
    /// <summary>What the first of a ground's looks has after its name: "Concrete 1".</summary>
    constexpr std::string_view FIRST_LOOK = " 1";
    constexpr int32_t LOOKS_MOST = 16;

    /// <summary>A kind of change: its name, and the members it takes with it.</summary>
    struct EditRule
    {
        MapEditKind kind;
        std::string_view word;
        std::vector<std::string_view> members;
    };

    const std::vector<EditRule>& rules()
    {
        static const std::vector<EditRule> ALL = {
            {MapEditKind::Paint, "paint", {"area"}},       {MapEditKind::Lay, "lay", {"path", "area"}},
            {MapEditKind::Trees, "trees", {"area"}},       {MapEditKind::Height, "height", {"area"}},
            {MapEditKind::Raise, "raise", {"area"}},       {MapEditKind::Flatten, "flatten", {}},
            {MapEditKind::Place, "place", {"at", "look"}}, {MapEditKind::Remove, "remove", {"at", "area"}}};
        return ALL;
    }

    std::string inQuotes(std::string_view word)
    {
        // What's quoted is a stranger's: a long one is cut.
        constexpr size_t QUOTED_MOST = 40;
        return word.size() <= QUOTED_MOST ? std::format("\"{}\"", word)
                                          : std::format("\"{}...\"", word.substr(0, QUOTED_MOST));
    }

    /// <summary>Whether <paramref name="part"/> is in <paramref name="name"/>, in any case.</summary>
    bool hasPart(std::string_view name, std::string_view part)
    {
        const auto lower = [](char letter) { return std::tolower(static_cast<unsigned char>(letter)); };
        return !std::ranges::search(name, part, {}, lower, lower).empty();
    }

    class ListReader
    {
    public:
        ListReader(std::string_view text, const MapEditWords& words, int32_t cells)
            : _text(text), _words(words), _cells(cells)
        {
        }

        MapEditList read()
        {
            if (_text.size() > EDIT_LIST_MOST)
            {
                _list.mistakes.push_back({.At = {}, .What = "a list of changes may be 1 MB long, and this is longer"});
                return std::move(_list);
            }

            const std::expected<MCJsonNode, MCTextMistake> root = MCJsonText::Read(_text);

            if (!root)
            {
                _list.mistakes.push_back(root.error());
            }
            else if (!root->Value.is_array())
            {
                mistake(root->Start, "a list of changes is in [ and ], each change in { and }");
            }
            else if (root->Items.size() > EDITS_MOST)
            {
                mistake(root->Start,
                        std::format("a list may have {} changes, and this has {}", EDITS_MOST, root->Items.size()));
            }
            else
            {
                std::ranges::for_each(root->Items, [this](const MCJsonNode& item) { readEdit(item); });
            }

            return std::move(_list);
        }

    private:
        void mistake(size_t at, std::string what)
        {
            // Finding a place reads the text from its start.
            if (_list.mistakes.size() >= MISTAKES_MOST)
            {
                return;
            }

            _list.mistakes.push_back({.At = MCJsonText::PlaceOf(_text, at), .What = std::move(what)});
        }

        /// <summary>The name <paramref name="word"/> may be meant for, to end its mistake with.</summary>
        static std::string meant(std::string_view word, const std::vector<std::string_view>& known)
        {
            const std::optional<std::string_view> nearest = MCNearestWord(word, known);
            return nearest.has_value() ? std::format("; did you mean {}?", inQuotes(*nearest)) : "";
        }

        void readEdit(const MCJsonNode& item)
        {
            if (!item.Value.is_object())
            {
                mistake(item.Start, R"(a change is in { and }, as { "paint": "Grass", "area": [0, 0, 20, 20] })");
                return;
            }

            const EditRule* rule = nullptr;
            const MCJsonNode* named = nullptr;

            for (const MCJsonNode& member : item.Items)
            {
                const auto known = std::ranges::find(rules(), member.Key, &EditRule::word);

                if (known == rules().end())
                {
                    continue;
                }

                if (rule != nullptr)
                {
                    mistake(member.KeyStart, std::format("one change can't be both {} and {}: make them two",
                                                         inQuotes(rule->word), inQuotes(known->word)));
                    return;
                }

                rule = &*known;
                named = &member;
            }

            if (rule == nullptr)
            {
                sayNoRule(item);
                return;
            }

            for (const MCJsonNode& member : item.Items)
            {
                if (&member != named && !std::ranges::contains(rule->members, member.Key))
                {
                    mistake(member.KeyStart, std::format("{} doesn't go with {}{}", inQuotes(member.Key),
                                                         inQuotes(rule->word), meant(member.Key, rule->members)));
                }
            }

            MapEdit edit{.kind = rule->kind, .place = MCJsonText::PlaceOf(_text, item.Start)};
            readWhat(edit, *named);
            readWhere(edit, *rule, item);
            _list.edits.push_back(std::move(edit));
        }

        void sayNoRule(const MCJsonNode& item)
        {
            std::vector<std::string_view> words;
            std::ranges::transform(rules(), std::back_inserter(words), &EditRule::word);

            for (const MCJsonNode& member : item.Items)
            {
                if (const std::string nearest = meant(member.Key, words); !nearest.empty())
                {
                    mistake(member.KeyStart, std::format("{} isn't a change{}", inQuotes(member.Key), nearest));
                    return;
                }
            }

            mistake(item.Start,
                    "a change says one of \"paint\", \"lay\", \"trees\", \"height\", \"raise\", \"flatten\", "
                    "\"place\" and \"remove\"");
        }

        /// <summary>What the change is about: its own name's value.</summary>
        void readWhat(MapEdit& edit, const MCJsonNode& node)
        {
            switch (edit.kind)
            {
                case MapEditKind::Paint:
                    edit.what = wordOf(node, "painted", _words.paint);
                    break;
                case MapEditKind::Lay:
                    edit.what = wordOf(node, "laid", _words.lay);
                    break;
                case MapEditKind::Trees:
                    edit.what = wordOf(node, "planted",
                                       {std::string(MapEditWord::Forest), std::string(MapEditWord::SprayTrees)});
                    break;
                case MapEditKind::Place:
                    edit.what = wordOf(node, "placed", _words.place);
                    break;
                case MapEditKind::Remove:
                {
                    std::vector<std::string> removable = _words.place;
                    removable.insert(removable.end(), _words.lay.begin(), _words.lay.end());
                    removable.emplace_back(MapEditWord::Trees);
                    removable.emplace_back(MapEditWord::Everything);
                    edit.what = wordOf(node, "removed", removable);
                    break;
                }
                case MapEditKind::Height:
                    edit.number = numberOf(node, 0, EDIT_HEIGHT_MOST).value_or(0);
                    break;
                case MapEditKind::Raise:
                {
                    edit.number = numberOf(node, -EDIT_HEIGHT_MOST, EDIT_HEIGHT_MOST).value_or(1);

                    if (edit.number == 0)
                    {
                        mistake(node.Start, "\"raise\" by 0 changes nothing");
                    }

                    break;
                }
                case MapEditKind::Flatten:
                    edit.area = readArea(node);
                    break;
            }
        }

        /// <summary>One of the palette's names; a look's number may be left out for the first ("Concrete").</summary>
        std::string wordOf(const MCJsonNode& node, std::string_view done, const std::vector<std::string>& known)
        {
            if (!node.Value.is_string())
            {
                mistake(node.Start, std::format("{} must be a name in quotes", inQuotes(node.Key)));
                return {};
            }

            const auto word = node.Value.get<std::string>();

            for (const std::string& start : {word, word + std::string(FIRST_LOOK)})
            {
                if (const auto found = std::ranges::find_if(known, [&start](const std::string& name)
                                                            { return isSameName(name, start); });
                    found != known.end())
                {
                    return *found;
                }
            }

            mistake(node.Start, std::format("{} isn't something that can be {} on this map{}", inQuotes(word), done,
                                            nearestOf(word, known)));
            return {};
        }

        /// <summary>What a name that isn't one of <paramref name="known"/> may be, to end its mistake with.</summary>
        static std::string nearestOf(std::string_view word, const std::vector<std::string>& known)
        {
            constexpr size_t LISTED_MOST = 16;
            constexpr size_t PART_LEAST = 3;
            std::vector<std::string_view> names(known.begin(), known.end());

            // "Concret" is nearer to "Concrete" than to "Concrete 1".
            for (const std::string_view name : known)
            {
                if (name.ends_with(FIRST_LOOK))
                {
                    names.push_back(name.substr(0, name.size() - FIRST_LOOK.size()));
                }
            }

            if (const std::string nearest = meant(word, names); !nearest.empty())
            {
                return nearest;
            }

            // "Road" for "Paved Road".
            if (const auto part =
                    std::ranges::find_if(names, [word](std::string_view name) { return hasPart(name, word); });
                part != names.end() && word.size() >= PART_LEAST)
            {
                return std::format("; did you mean {}?", inQuotes(*part));
            }

            if (known.size() > LISTED_MOST)
            {
                return "; show's --types lists what can";
            }

            std::string all;

            for (const std::string& name : known)
            {
                all += (all.empty() ? ": " : ", ") + name;
            }

            return all;
        }

        std::optional<int32_t> numberOf(const MCJsonNode& node, int32_t least, int32_t most)
        {
            if (!node.Value.is_number_integer() || node.Value.get<int64_t>() < least ||
                node.Value.get<int64_t>() > most ||
                (node.Value.is_number_unsigned() && node.Value.get<uint64_t>() > static_cast<uint64_t>(most)))
            {
                mistake(node.Start,
                        std::format("{} must be a whole number from {} to {}", inQuotes(node.Key), least, most));
                return std::nullopt;
            }

            return node.Value.get<int32_t>();
        }

        void readWhere(MapEdit& edit, const EditRule& rule, const MCJsonNode& item)
        {
            if (rule.members.empty())
            {
                return;
            }

            const auto member = [&](std::string_view key)
            { return std::ranges::contains(rule.members, key) ? item.Find(key) : std::nullopt; };
            const auto path = member("path");
            const auto at = member("at");
            const auto area = member("area");

            if (path.has_value() + at.has_value() + area.has_value() != 1)
            {
                std::string places;

                for (const std::string_view key : rule.members)
                {
                    places += key == "look" ? "" : std::format("{}{}", places.empty() ? "" : " or ", inQuotes(key));
                }

                mistake(item.Start, std::format("{} needs {}{}", inQuotes(rule.word),
                                                places.contains(" or ") ? "one of " : "", places));
                return;
            }

            if (path.has_value())
            {
                readPath(edit, path->get());
            }
            else if (at.has_value())
            {
                edit.at = cellOf(at->get(), "at");
            }
            else
            {
                edit.area = readArea(area->get());
            }

            if (const auto look = member("look"); look.has_value())
            {
                edit.look = numberOf(look->get(), 1, LOOKS_MOST).value_or(1);
            }
        }

        void readPath(MapEdit& edit, const MCJsonNode& node)
        {
            if (!node.Value.is_array() || node.Items.empty() || node.Items.size() > PATH_MOST)
            {
                mistake(node.Start, std::format("\"path\" must be 1 to {} places, as [[30, 40], [30, 70]]", PATH_MOST));
                return;
            }

            for (const MCJsonNode& place : node.Items)
            {
                edit.path.push_back(cellOf(place, "path").value_or(MCMapCell{}));
            }
        }

        std::optional<MCMapCell> cellOf(const MCJsonNode& node, std::string_view key)
        {
            const std::optional<std::vector<int32_t>> numbers = cellsOf(node, CELL_NUMBERS);

            if (!numbers.has_value())
            {
                mistake(node.Start, std::format("a place in {} must be [column, row], each from 0 to {}", inQuotes(key),
                                                _cells - 1));
                return std::nullopt;
            }

            return MCMapCell{.Col = (*numbers)[0], .Row = (*numbers)[1]};
        }

        std::optional<CellArea> readArea(const MCJsonNode& node)
        {
            const std::optional<std::vector<int32_t>> numbers = cellsOf(node, AREA_NUMBERS);

            if (!numbers.has_value())
            {
                mistake(node.Start, std::format("{} must be the area's corners, [column, row, column, row], each from "
                                                "0 to {}",
                                                inQuotes(node.Key), _cells - 1));
                return std::nullopt;
            }

            const auto [left, right] = std::minmax((*numbers)[0], (*numbers)[2]);
            const auto [top, bottom] = std::minmax((*numbers)[1], (*numbers)[3]);
            return CellArea{.left = left, .top = top, .right = right, .bottom = bottom};
        }

        /// <summary><paramref name="count"/> columns and rows of the map, or none when the value isn't that.</summary>
        std::optional<std::vector<int32_t>> cellsOf(const MCJsonNode& node, size_t count) const
        {
            if (!node.Value.is_array() || node.Value.size() != count)
            {
                return std::nullopt;
            }

            std::vector<int32_t> numbers;

            for (const MCOrderedJson& number : node.Value)
            {
                if (!number.is_number_integer() || number < 0 || number >= _cells)
                {
                    return std::nullopt;
                }

                numbers.push_back(number.get<int32_t>());
            }

            return numbers;
        }

        std::string_view _text;
        const MapEditWords& _words;
        int32_t _cells;
        MapEditList _list;
    };
}

MapEditList readEditList(std::string_view text, const MapEditWords& words, int32_t cells)
{
    return ListReader(text, words, cells).read();
}

std::string_view editWord(MapEditKind kind)
{
    return std::ranges::find(rules(), kind, &EditRule::kind)->word;
}
