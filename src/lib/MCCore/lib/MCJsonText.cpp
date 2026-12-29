#include "lib/MCJsonText.h"

#include <algorithm>
#include <format>
#include <functional>
#include <iterator>
#include <optional>
#include <ranges>
#include <unordered_set>
#include <utility>

namespace
{
    /// <summary>The longest line a value is kept on, and what a level is set in by.</summary>
    constexpr size_t LineMost = 118;
    constexpr size_t IndentStep = 2;
    /// <summary>The most pairs of values compared to match two lists; longer ones are matched by place.</summary>
    constexpr size_t PairsMost = 4'000'000;
    constexpr std::string_view Spaces = " \t\r\n";
    /// <summary>What some of Windows' editors put before a UTF-8 text.</summary>
    constexpr std::string_view ByteOrderMark = "\xEF\xBB\xBF";
    constexpr std::string_view WindowsLineEnd = "\r\n";
    constexpr std::string_view LineComment = "//";
    constexpr std::string_view BlockComment = "/*";
    constexpr std::string_view BlockCommentEnd = "*/";

    /// <summary>A mistake at a byte of the text, thrown and caught within <see cref="MCJsonText::Read"/>.</summary>
    struct MCReadStop
    {
        size_t At = 0;
        std::string What;
    };

    [[noreturn]] void Stop(size_t at, std::string what)
    {
        // NOLINTNEXTLINE(bugprone-std-exception-baseclass): caught by its own type alone, inside the reader
        throw MCReadStop{at, std::move(what)};
    }

    /// <summary>The byte after the comment that starts at <paramref name="at"/>, a line's end left to what follows.</summary>
    size_t CommentEnd(std::string_view text, size_t at)
    {
        if (text.substr(at).starts_with(LineComment))
        {
            return std::min(text.find('\n', at), text.size());
        }

        const size_t end = text.find(BlockCommentEnd, at + BlockComment.size());

        if (end == std::string_view::npos)
        {
            Stop(at, "this comment has no */ to end it");
        }

        return end + BlockCommentEnd.size();
    }

    bool IsComment(std::string_view text, size_t at)
    {
        return text.substr(at).starts_with(LineComment) || text.substr(at).starts_with(BlockComment);
    }

    /// <summary>The first byte from <paramref name="at"/> that is no space or comment.</summary>
    size_t PastTrivia(std::string_view text, size_t at)
    {
        while (at < text.size())
        {
            if (Spaces.contains(text[at]))
            {
                at++;
            }
            else if (IsComment(text, at))
            {
                at = CommentEnd(text, at);
            }
            else
            {
                break;
            }
        }

        return at;
    }

    /// <summary>Whether <paramref name="byte"/> goes on with a UTF-8 letter begun before it.</summary>
    bool IsRestOfLetter(char byte)
    {
        return (static_cast<unsigned char>(byte) & 0xc0) == 0x80;
    }

    /// <summary>What stands at <paramref name="at"/>, for a mistake's sentence.</summary>
    std::string Found(std::string_view text, size_t at)
    {
        if (at >= text.size())
        {
            return "the end of the file";
        }

        size_t end = at + 1;

        while (end < text.size() && IsRestOfLetter(text[end]))
        {
            end++;
        }

        return std::format("'{}'", text.substr(at, end - at));
    }

    /// <summary>Where a member or a list's value starts: at its name, if it has one.</summary>
    size_t ItemStart(const MCJsonNode& item)
    {
        return item.KeyStart != 0 ? item.KeyStart : item.Start;
    }

    /// <summary>The reader: a value after another down the text, the simple ones read by the library.</summary>
    class MCJsonReader
    {
    public:
        explicit MCJsonReader(std::string_view text) : _text(text) {}

        MCJsonNode Whole()
        {
            MCJsonNode root = Value(PastTrivia(_text, _text.starts_with(ByteOrderMark) ? ByteOrderMark.size() : 0), 1);
            const size_t rest = PastTrivia(_text, root.End);

            if (rest != _text.size())
            {
                Stop(rest, std::format("{} after the end of the file's last value", Found(_text, rest)));
            }

            return root;
        }

    private:
        MCJsonNode Value(size_t at, int32_t depth)
        {
            if (depth > MCJsonText::DepthMost)
            {
                Stop(at, "too many values inside each other");
            }

            if (at >= _text.size())
            {
                Stop(at, "a value is missing at the end of the file");
            }

            switch (_text[at])
            {
                case '{':
                    return Object(at, depth);
                case '[':
                    return Array(at, depth);
                case '"':
                    return Simple(at, StringEnd(at));
                default:
                    return Simple(at, WordEnd(at));
            }
        }

        size_t StringEnd(size_t at) const
        {
            for (size_t i = at + 1; i < _text.size() && _text[i] != '\n'; i++)
            {
                if (_text[i] == '\\')
                {
                    i++;
                }
                else if (_text[i] == '"')
                {
                    return i + 1;
                }
            }

            Stop(at, "this text has no \" to end it");
        }

        size_t WordEnd(size_t at) const
        {
            constexpr std::string_view Ends = " \t\r\n,:[]{}\"/";
            const size_t end = std::min(_text.find_first_of(Ends, at), _text.size());

            if (end == at)
            {
                Stop(at, std::format("a value is missing before {}", Found(_text, at)));
            }

            return end;
        }

        /// <summary>A text, a number, true, false or null.</summary>
        MCJsonNode Simple(size_t at, size_t end) const
        {
            const std::string_view word = _text.substr(at, end - at);
            MCJsonNode node{.Start = at, .End = end};
            node.Value = MCOrderedJson::parse(word, nullptr, false);

            // The library takes a zero byte for the end, and what is before it for all of it.
            if (node.Value.is_discarded() || word.contains('\0'))
            {
                Stop(at, word.starts_with('"')
                             ? "this text holds a \\ or a letter JSON can't read (write \\ as \\\\)"
                             : std::format("{} is neither a number, true nor false (put \" around a text)", word));
            }

            return node;
        }

        MCJsonNode Object(size_t at, int32_t depth)
        {
            MCJsonNode node{.Start = at, .Value = MCOrderedJson::object()};
            // An ordered object looks for each name among all before it, so it's filled as the list it is, and the names
            // given are kept apart.
            auto& members = node.Value.get_ref<MCOrderedJson::object_t&>();
            std::unordered_set<std::string> names;
            size_t next = PastTrivia(_text, at + 1);

            while (next < _text.size() && _text[next] != '}')
            {
                if (_text[next] != '"')
                {
                    Stop(next, std::format("a name in \" is missing before {}", Found(_text, next)));
                }

                const size_t keyStart = next;
                std::string key = Simple(next, StringEnd(next)).Value.get<std::string>();
                next = PastTrivia(_text, StringEnd(next));

                if (next >= _text.size() || _text[next] != ':')
                {
                    Stop(next, std::format("a : is missing after \"{}\"", key));
                }

                if (!names.insert(key).second)
                {
                    Stop(keyStart, std::format("\"{}\" is given twice", key));
                }

                MCJsonNode value = Value(PastTrivia(_text, next + 1), depth + 1);
                value.KeyStart = keyStart;
                value.Key = std::move(key);
                members.push_back({value.Key, value.Value});
                next = Separator(value.End, '}');
                node.Items.push_back(std::move(value));
            }

            return Closed(std::move(node), next, '}');
        }

        MCJsonNode Array(size_t at, int32_t depth)
        {
            MCJsonNode node{.Start = at, .Value = MCOrderedJson::array()};
            size_t next = PastTrivia(_text, at + 1);

            while (next < _text.size() && _text[next] != ']')
            {
                node.Items.push_back(Value(next, depth + 1));
                node.Value.push_back(node.Items.back().Value);
                next = Separator(node.Items.back().End, ']');
            }

            return Closed(std::move(node), next, ']');
        }

        /// <summary>The next value's first byte, past a comma, or the closing bracket's.</summary>
        size_t Separator(size_t at, char close) const
        {
            const size_t next = PastTrivia(_text, at);

            if (next < _text.size() && _text[next] == ',')
            {
                return PastTrivia(_text, next + 1);
            }

            if (next < _text.size() && _text[next] != close)
            {
                Stop(at, std::format("a comma or a {} is missing before {}", close, Found(_text, next)));
            }

            return next;
        }

        MCJsonNode Closed(MCJsonNode node, size_t at, char close) const
        {
            if (at >= _text.size())
            {
                Stop(node.Start, std::format("this {} has no {} to close it", _text[node.Start], close));
            }

            node.End = at + 1;
            return node;
        }

        std::string_view _text;
    };

    /// <summary>The member <paramref name="name"/> of the object <paramref name="value"/>, or an empty one.</summary>
    MCOrderedJson MemberOf(const MCOrderedJson& value, std::string_view name)
    {
        const auto found = value.find(name);
        return found != value.end() ? *found : MCOrderedJson::object();
    }

    /// <summary>Whether members that both objects have stand in another order in <paramref name="b"/>.</summary>
    bool IsMoved(const MCOrderedJson& a, const MCOrderedJson& b)
    {
        const auto inBoth = [](const MCOrderedJson& of, const MCOrderedJson& other)
        {
            std::vector<std::string> names;

            for (const auto& item : of.items())
            {
                if (other.contains(item.key()))
                {
                    names.push_back(item.key());
                }
            }

            return names;
        };

        return a.is_object() && b.is_object() && inBoth(a, b) != inBoth(b, a);
    }

    std::string Quoted(std::string_view key)
    {
        return MCOrderedJson(key).dump();
    }

    /// <summary>Whether <paramref name="value"/> holds more than a place does: named values, or values of its own.</summary>
    bool IsThing(const MCOrderedJson& value)
    {
        return (value.is_object() && !value.empty()) ||
               (value.is_array() &&
                std::ranges::any_of(value, [](const MCOrderedJson& item) { return item.is_structured(); }));
    }

    /// <summary>
    /// <paramref name="value"/>, its first line starting at column <paramref name="column"/>, the lines it needs past it
    /// set in from <paramref name="indent"/>.
    /// </summary>
    std::string Laid(const MCOrderedJson& value, size_t indent, size_t column, int32_t depth)
    {
        // The file itself, and a list of things directly in it, are never on one line; a list of places may be.
        const bool open = value.is_structured() && !value.empty() &&
                          (depth == 0 || (depth == 1 && std::ranges::any_of(value, IsThing)));

        if (!open)
        {
            std::string line = MCJsonText::OnOneLine(value);

            if (!value.is_structured() || value.empty() || column + line.size() < LineMost)
            {
                return line;
            }
        }

        const size_t inner = indent + IndentStep;
        std::string text(1, value.is_object() ? '{' : '[');
        bool first = true;

        for (const auto& item : value.items())
        {
            const std::string key = value.is_object() ? Quoted(item.key()) + ": " : "";
            text += first ? "\n" : ",\n";
            text += std::string(inner, ' ') + key + Laid(item.value(), inner, inner + key.size(), depth + 1);
            first = false;
        }

        text += "\n" + std::string(indent, ' ');
        text += value.is_object() ? '}' : ']';
        return text;
    }

    /// <summary>One value of an object or a list as it's written again.</summary>
    struct MCPiece
    {
        /// <summary>What stands before it: the spaces, line ends and comments.</summary>
        std::string Lead;
        /// <summary>Its name, if any, and itself.</summary>
        std::string Body;
        /// <summary>The comment after it on its line.</summary>
        std::string Tail;
        /// <summary>Whether the text had it, its lead its own.</summary>
        bool IsOld = false;
    };

    bool HasComment(std::string_view trivia)
    {
        return trivia.contains('/');
    }

    bool HasLine(std::string_view trivia)
    {
        return trivia.contains('\n');
    }

    /// <summary>The last line of <paramref name="lead"/>, with the line end before it: the layout without comments.</summary>
    std::string_view LayoutOf(std::string_view lead)
    {
        const size_t line = lead.rfind('\n');
        const std::string_view last = line == std::string_view::npos ? lead : lead.substr(line);
        return HasComment(last) ? std::string_view(" ") : last;
    }

    /// <summary>Whether <paramref name="tail"/> ends in a comment that would take in what follows on its line.</summary>
    bool RunsOn(std::string_view tail)
    {
        size_t at = 0;
        bool line = false;

        while (at < tail.size())
        {
            if (IsComment(tail, at))
            {
                line = tail.substr(at).starts_with(LineComment);
                at = CommentEnd(tail, at);
            }
            else
            {
                at++;
            }
        }

        return line;
    }

    /// <summary>The writer over a text: each value that changed written again, the rest copied.</summary>
    class MCJsonEditor
    {
    public:
        /// <summary>
        /// An editor of <paramref name="text"/>, whose outermost object's member <paramref name="moved"/> has its own members
        /// in a new order; empty for none. <paramref name="isAnother"/>: MCChange's.
        /// </summary>
        MCJsonEditor(std::string_view text, std::string_view moved, MCJsonText::MCIsAnother isAnother)
            : _text(text), _moved(moved), _isAnother(std::move(isAnother))
        {
        }

        std::string Value(const MCJsonNode& node, const MCOrderedJson& before, const MCOrderedJson& after,
                          int32_t depth)
        {
            if (MCJsonText::Same(before, after) && !IsMovedAt(node, depth) && (depth != 0 || _moved.empty()))
            {
                return Copied(node.Start, node.End);
            }

            // Nothing in it whose layout to follow, nor a comment to keep: a new one.
            if (node.Items.empty() && !HasComment(_text.substr(node.Start, node.End - node.Start)))
            {
                return Fresh(after, ItemStart(node), node.Start, depth);
            }

            if (node.Value.is_object() && before.is_object() && after.is_object())
            {
                return Object(node, before, after, depth);
            }

            if (node.Value.is_array() && before.is_array() && after.is_array() && before.size() == node.Items.size())
            {
                return Array(node, before, after, depth);
            }

            // A list of one that the text has says no more than the one thing in it.
            if (node.Value.is_array() && node.Items.size() == 1 && before.is_object())
            {
                return Array(node, MCOrderedJson::array({before}),
                             after.is_array() ? after : MCOrderedJson::array({after}), depth);
            }

            // One order that is now the first of two, or the other way: a list of one is written as the thing itself.
            if (const std::string_view own = _text.substr(node.Start, node.End - node.Start);
                node.Value.is_object() && before.is_object() && after.is_array() && (HasComment(own) || HasLine(own)))
            {
                return OneOfList(node, before, after, depth);
            }

            if (node.Value.is_array() && before.is_array() && after.is_object() && before.size() == node.Items.size())
            {
                return LeftOfList(node, before, after, depth);
            }

            return Fresh(after, ItemStart(node), node.Start, depth);
        }

    private:
        /// <summary>Whether <paramref name="node"/> is the one whose members are in a new order.</summary>
        bool IsMovedAt(const MCJsonNode& node, int32_t depth) const
        {
            return depth == 1 && !_moved.empty() && node.Key == _moved;
        }

        /// <summary>
        /// What <paramref name="before"/> and <paramref name="after"/> call the member the text calls
        /// <paramref name="key"/>: another name only when neither has that one, and one of them has it in other capitals.
        /// </summary>
        static std::string NameIn(const std::string& key, const MCOrderedJson& before, const MCOrderedJson& after)
        {
            if (before.contains(key) || after.contains(key))
            {
                return key;
            }

            const auto letter = [](char byte)
            { return byte >= 'A' && byte <= 'Z' ? static_cast<char>(byte + ('a' - 'A')) : byte; };

            for (const std::reference_wrapper<const MCOrderedJson> values : {std::cref(before), std::cref(after)})
            {
                for (const auto& item : values.get().items())
                {
                    if (std::ranges::equal(item.key(), key, {}, letter, letter))
                    {
                        return item.key();
                    }
                }
            }

            return key;
        }

        /// <summary>
        /// Puts <paramref name="pieces"/>, called <paramref name="keys"/>, in the order <paramref name="after"/> has them
        /// in; one it hasn't stays after the one it stood after.
        /// </summary>
        static void PutInOrder(std::vector<MCPiece>& pieces, std::vector<std::string>& keys, const MCOrderedJson& after)
        {
            std::vector<std::pair<ptrdiff_t, size_t>> order;

            for (size_t i = 0; i < keys.size(); i++)
            {
                const auto place = after.find(keys[i]);
                order.emplace_back(place != after.end() ? std::distance(after.begin(), place)
                                   : i > 0              ? order.back().first
                                                        : -1,
                                   i);
            }

            std::ranges::sort(order);
            std::vector<MCPiece> moved;
            std::vector<std::string> names;

            for (const size_t from : order | std::views::values)
            {
                moved.push_back(std::move(pieces[from]));
                names.push_back(std::move(keys[from]));
            }

            const auto first = std::ranges::find(order, size_t{0}, &std::pair<ptrdiff_t, size_t>::second);
            SetInAsNext(moved[static_cast<size_t>(first - order.begin())], moved.front());
            pieces = std::move(moved);
            keys = std::move(names);
        }

        /// <summary>
        /// Sets in <paramref name="piece"/>, once the first, as <paramref name="beside"/> is: it may have stood right after
        /// the bracket.
        /// </summary>
        static void SetInAsNext(MCPiece& piece, const MCPiece& beside)
        {
            if (!HasLine(piece.Lead) && !HasComment(piece.Lead))
            {
                piece.Lead = LayoutOf(beside.Lead);
            }
        }

        std::string Copied(size_t from, size_t to) const { return std::string(_text.substr(from, to - from)); }

        /// <summary>A new value where the text's line at <paramref name="lineOf"/> is set in as it is.</summary>
        std::string Fresh(const MCOrderedJson& value, size_t lineOf, size_t at, int32_t depth) const
        {
            return Laid(value, IndentAt(lineOf), at - LineStart(at), depth);
        }

        /// <summary>How far the text's line at <paramref name="at"/> is set in.</summary>
        size_t IndentAt(size_t at) const
        {
            const size_t line = LineStart(at);
            return std::min(_text.find_first_not_of(" \t", line), _text.size()) - line;
        }

        /// <summary><paramref name="text"/>, set in <paramref name="from"/>, with its lines after the first set in <paramref name="to"/>.</summary>
        static std::string SetIn(std::string_view text, size_t from, size_t to)
        {
            std::string moved;

            for (size_t at = 0; at < text.size();)
            {
                const size_t end = std::min(text.find('\n', at), text.size() - 1) + 1;
                std::string_view line = text.substr(at, end - at);

                if (at > 0 && line != "\n")
                {
                    const size_t spaces = std::min(line.find_first_not_of(" \t"), line.size());
                    line.remove_prefix(std::min(spaces, from));
                    moved += std::string(to, ' ');
                }

                moved += line;
                at = end;
            }

            return moved;
        }

        /// <summary>The list <paramref name="after"/>, which <paramref name="node"/> is now one of: its own text among the others.</summary>
        std::string OneOfList(const MCJsonNode& node, const MCOrderedJson& before, const MCOrderedJson& after,
                              int32_t depth)
        {
            const std::vector<std::optional<size_t>> from = Matched(MCOrderedJson::array({before}), after);
            const size_t outer = IndentAt(ItemStart(node));
            const size_t inner = outer + IndentStep;
            const std::string lead = "\n" + std::string(inner, ' ');
            std::string text = "[";

            for (size_t i = 0; i < after.size(); i++)
            {
                text += (i > 0 ? "," : "") + lead;
                text += from[i].has_value() && after[i].is_object()
                            ? SetIn(Value(node, before, after[i], depth), outer, inner)
                            : Laid(after[i], inner, inner, depth + 1);
            }

            return text + "\n" + std::string(outer, ' ') + "]";
        }

        /// <summary>The one thing the list <paramref name="node"/> is left with, <paramref name="after"/>, by its text there.</summary>
        std::string LeftOfList(const MCJsonNode& node, const MCOrderedJson& before, const MCOrderedJson& after,
                               int32_t depth)
        {
            const std::optional<size_t> from = Matched(before, MCOrderedJson::array({after})).front();

            if (!from.has_value() || !before[*from].is_object())
            {
                return Fresh(after, ItemStart(node), node.Start, depth);
            }

            const MCJsonNode& item = node.Items[*from];
            return SetIn(Value(item, before[*from], after, depth), IndentAt(item.Start), IndentAt(ItemStart(node)));
        }

        size_t LineStart(size_t at) const
        {
            const size_t end = at == 0 ? std::string_view::npos : _text.rfind('\n', at - 1);
            return end == std::string_view::npos ? 0 : end + 1;
        }

        /// <summary>
        /// The text's pieces of <paramref name="node"/>, their bodies still to come, and in <paramref name="closing"/>
        /// what stands before its closing bracket.
        /// </summary>
        std::vector<MCPiece> Pieces(const MCJsonNode& node, std::string& closing) const
        {
            std::vector<MCPiece> pieces;
            size_t at = node.Start + 1;

            for (const MCJsonNode& item : node.Items)
            {
                MCPiece piece{.Lead = Copied(at, ItemStart(item)), .IsOld = true};
                const size_t after = PastTrivia(_text, item.End);
                size_t tailFrom = item.End;

                if (_text[after] == ',')
                {
                    if (const std::string early = Copied(item.End, after); HasComment(early))
                    {
                        piece.Tail = " " + early.substr(early.find('/'));
                        piece.Tail.erase(piece.Tail.find_last_not_of(Spaces) + 1);
                    }

                    tailFrom = after + 1;
                }

                // The rest of the line is its tail if a comment is on it, or the next one's lead.
                const size_t lineEnd = std::min(TailEnd(tailFrom), PastTrivia(_text, tailFrom));

                if (const std::string tail = Copied(tailFrom, lineEnd); HasComment(tail))
                {
                    piece.Tail += tail;
                    at = lineEnd;
                }
                else
                {
                    at = tailFrom;
                }

                pieces.push_back(std::move(piece));
            }

            closing = Copied(at, node.End - 1);
            return pieces;
        }

        /// <summary>The end of the line's trivia from <paramref name="at"/>, a comment over several lines whole.</summary>
        size_t TailEnd(size_t at) const
        {
            while (at < _text.size() && _text[at] != '\n')
            {
                if (IsComment(_text, at))
                {
                    at = CommentEnd(_text, at);
                }
                else if (Spaces.contains(_text[at]))
                {
                    at++;
                }
                else
                {
                    break;
                }
            }

            return at;
        }

        std::string Object(const MCJsonNode& node, const MCOrderedJson& before, const MCOrderedJson& after,
                           int32_t depth)
        {
            std::string closing;
            std::vector<MCPiece> old = Pieces(node, closing);
            std::vector<MCPiece> kept;
            std::vector<std::string> keys;
            const bool drops = _isAnother && _isAnother(before, after);
            bool changed = false;

            for (size_t i = 0; i < node.Items.size(); i++)
            {
                const MCJsonNode& item = node.Items[i];
                const std::string key = NameIn(item.Key, before, after);
                const auto was = before.find(key);
                const auto now = after.find(key);

                if (now == after.end() && (was != before.end() || drops))
                {
                    changed = true;
                    continue;
                }

                // In neither: spelled out though it needn't be, and still so.
                const bool stays = now == after.end();
                old[i].Body = Copied(item.KeyStart, item.Start) +
                              (stays ? Copied(item.Start, item.End)
                                     : Value(item, was != before.end() ? *was : item.Value, *now, depth + 1));
                kept.push_back(std::move(old[i]));
                keys.push_back(key);
            }

            if (IsMovedAt(node, depth) && !kept.empty())
            {
                PutInOrder(kept, keys, after);
                changed = true;
            }

            size_t place = 0;

            for (const auto& item : after.items())
            {
                if (const auto there = std::ranges::find(keys, item.key()); there != keys.end())
                {
                    place = static_cast<size_t>(there - keys.begin()) + 1;
                    continue;
                }

                const std::string name = Quoted(item.key()) + ": ";
                Insert(kept, place, node, depth, name, item.value());
                keys.insert(keys.begin() + static_cast<ptrdiff_t>(place), item.key());
                place++;
                changed = true;
            }

            return changed ? Rebuilt(node, kept, closing) : InPlace(node, kept);
        }

        std::string Array(const MCJsonNode& node, const MCOrderedJson& before, const MCOrderedJson& after,
                          int32_t depth)
        {
            std::string closing;
            std::vector<MCPiece> old = Pieces(node, closing);
            const std::vector<std::optional<size_t>> from = Matched(before, after);
            std::vector<MCPiece> kept;

            for (size_t i = 0; i < after.size(); i++)
            {
                if (from[i].has_value())
                {
                    const size_t was = *from[i];
                    old[was].Body = Value(node.Items[was], before[was], after[i], depth + 1);
                    kept.push_back(std::move(old[was]));
                }
                else
                {
                    Insert(kept, kept.size(), node, depth, "", after[i]);
                }
            }

            const std::optional<size_t> first = [&from]() -> std::optional<size_t>
            {
                const auto place = std::ranges::find(from, std::optional<size_t>(0));
                return place != from.end() ? std::optional(static_cast<size_t>(place - from.begin())) : std::nullopt;
            }();

            if (first.has_value() && *first > 0)
            {
                SetInAsNext(kept[*first], kept.front());
            }

            bool same = after.size() == before.size();

            for (size_t i = 0; i < from.size() && same; i++)
            {
                same = from[i] == i;
            }

            return same ? InPlace(node, kept) : Rebuilt(node, kept, closing);
        }

        /// <summary>
        /// For each value of <paramref name="after"/>, the one of <paramref name="before"/> it was: the longest run of
        /// the same values in the same order, then the same ones that moved, then those between two of the run taken in
        /// turn.
        /// </summary>
        static std::vector<std::optional<size_t>> Matched(const MCOrderedJson& before, const MCOrderedJson& after)
        {
            const size_t rows = before.size();
            const size_t cols = after.size();
            std::vector<std::optional<size_t>> from(cols);
            std::vector<uint8_t> isTaken(rows);
            // The run's pairs, and the ends of both lists.
            std::vector<std::pair<size_t, size_t>> run;

            const auto take = [&](size_t r, size_t c)
            {
                from[c] = r;
                isTaken[r] = 1;
            };

            if (rows * cols <= PairsMost)
            {
                // longest[r][c]: the most that match among the values from r and c on.
                std::vector<std::vector<uint32_t>> longest(rows + 1, std::vector<uint32_t>(cols + 1));

                for (size_t r = rows; r-- > 0;)
                {
                    for (size_t c = cols; c-- > 0;)
                    {
                        longest[r][c] = MCJsonText::Same(before[r], after[c])
                                            ? longest[r + 1][c + 1] + 1
                                            : std::max(longest[r + 1][c], longest[r][c + 1]);
                    }
                }

                for (size_t r = 0, c = 0; r < rows && c < cols;)
                {
                    if (MCJsonText::Same(before[r], after[c]))
                    {
                        take(r, c);
                        run.emplace_back(r++, c++);
                    }
                    else if (longest[r + 1][c] >= longest[r][c + 1])
                    {
                        r++;
                    }
                    else
                    {
                        c++;
                    }
                }

                for (size_t c = 0; c < cols; c++)
                {
                    for (size_t r = 0; r < rows && !from[c].has_value(); r++)
                    {
                        if (isTaken[r] == 0 && MCJsonText::Same(before[r], after[c]))
                        {
                            take(r, c);
                        }
                    }
                }
            }

            run.emplace_back(rows, cols);
            size_t row = 0;
            size_t col = 0;

            for (const auto& [rowEnd, colEnd] : run)
            {
                while (row < rowEnd && col < colEnd)
                {
                    if (isTaken[row] != 0)
                    {
                        row++;
                    }
                    else if (from[col].has_value())
                    {
                        col++;
                    }
                    else
                    {
                        take(row++, col++);
                    }
                }

                row = rowEnd + 1;
                col = colEnd + 1;
            }

            return from;
        }

        /// <summary>Puts a new value at <paramref name="place"/>, set out as its neighbours are.</summary>
        void Insert(std::vector<MCPiece>& pieces, size_t place, const MCJsonNode& node, int32_t depth,
                    const std::string& name, const MCOrderedJson& value) const
        {
            MCPiece piece;
            size_t indent = IndentAt(node.Start) + IndentStep;

            if (!pieces.empty())
            {
                // The first may stand right after the bracket: a second's lead says more.
                const size_t beside = place > 0 ? place - 1 : 0;
                piece.Lead = LayoutOf(pieces[beside == 0 && pieces.size() > 1 ? 1 : beside].Lead);
                piece.Lead = piece.Lead.empty() ? " " : piece.Lead;
            }
            else
            {
                piece.Lead = depth <= 1 ? "\n" + std::string(indent, ' ') : (name.empty() ? "" : " ");
            }

            if (HasLine(piece.Lead))
            {
                indent = piece.Lead.size() - 1;
            }

            piece.Body = name + Laid(value, indent, indent + name.size(), depth + 1);
            pieces.insert(pieces.begin() + static_cast<ptrdiff_t>(place), std::move(piece));
        }

        /// <summary><paramref name="node"/> with the same values in the same places, each its new text.</summary>
        std::string InPlace(const MCJsonNode& node, const std::vector<MCPiece>& pieces) const
        {
            std::string text;
            size_t at = node.Start;

            for (size_t i = 0; i < pieces.size(); i++)
            {
                const MCJsonNode& item = node.Items[i];
                text += Copied(at, ItemStart(item)) + pieces[i].Body;
                at = item.End;
            }

            return text + Copied(at, node.End);
        }

        /// <summary><paramref name="node"/> written again from <paramref name="pieces"/>.</summary>
        std::string Rebuilt(const MCJsonNode& node, std::vector<MCPiece>& pieces, std::string closing) const
        {
            std::string text(1, _text[node.Start]);

            // What now comes first stands where the first did, unless it has comments or a line of its own.
            if (!pieces.empty() && !node.Items.empty() && !HasLine(pieces.front().Lead) &&
                !HasComment(pieces.front().Lead))
            {
                const std::string lead = Copied(node.Start + 1, ItemStart(node.Items.front()));
                pieces.front().Lead = HasLine(lead) ? LayoutOf(lead) : (HasComment(lead) ? " " : lead);
            }

            if (pieces.empty())
            {
                closing = HasComment(closing) ? closing : "";
            }
            else if (!HasLine(closing) && HasLine(pieces.back().Lead))
            {
                closing += "\n" + std::string(IndentAt(node.Start), ' ');
            }

            for (size_t i = 0; i < pieces.size(); i++)
            {
                const MCPiece& piece = pieces[i];
                text += piece.Lead + piece.Body;
                text += i + 1 < pieces.size() ? "," : "";
                text += piece.Tail;

                // A // comment takes in the rest of its line.
                const std::string& next = i + 1 < pieces.size() ? pieces[i + 1].Lead : closing;

                if (RunsOn(piece.Tail) && !next.starts_with('\n'))
                {
                    text += "\n";
                }
            }

            return text + closing + _text[node.End - 1];
        }

        std::string_view _text;
        std::string_view _moved;
        MCJsonText::MCIsAnother _isAnother;
    };
}

MCOptionalRef<const MCJsonNode> MCJsonNode::Find(std::string_view key) const
{
    const auto found = std::ranges::find(Items, key, &MCJsonNode::Key);
    return Value.is_object() && found != Items.end() ? MCOptionalRef<const MCJsonNode>(*found) : std::nullopt;
}

std::expected<MCJsonNode, MCTextMistake> MCJsonText::Read(std::string_view text)
{
    try
    {
        return MCJsonReader(text).Whole();
    }
    catch (const MCReadStop& stop)
    {
        return std::unexpected(MCTextMistake{.At = PlaceOf(text, stop.At), .What = stop.What});
    }
}

MCTextPlaces::MCTextPlaces(std::string_view text) : _size(text.size())
{
    for (size_t at = 0; at < text.size(); at++)
    {
        if (text[at] == '\n')
        {
            _lineStarts.push_back(at + 1);
        }
        else if (IsRestOfLetter(text[at]))
        {
            _restsOfLetters.push_back(at);
        }
    }
}

MCTextPlace MCTextPlaces::Of(size_t offset) const
{
    const auto next = std::ranges::upper_bound(_lineStarts, offset);
    const size_t start = next == _lineStarts.begin() ? 0 : *std::prev(next);
    const size_t end = (std::min)(offset, _size);
    const auto rests =
        std::ranges::lower_bound(_restsOfLetters, end) - std::ranges::lower_bound(_restsOfLetters, start);
    const size_t letters = end - start - static_cast<size_t>(rests);
    return {.Line = static_cast<int32_t>(next - _lineStarts.begin()) + 1, .Column = static_cast<int32_t>(letters) + 1};
}

MCTextPlace MCJsonText::PlaceOf(std::string_view text, size_t offset)
{
    return MCTextPlaces(text).Of(offset);
}

std::string MCJsonText::OnOneLine(const MCOrderedJson& value)
{
    if (!value.is_structured() || value.empty())
    {
        return value.dump();
    }

    std::string text;

    for (const auto& item : value.items())
    {
        text += text.empty() ? "" : ", ";
        text += value.is_object() ? Quoted(item.key()) + ": " : "";
        text += OnOneLine(item.value());
    }

    return value.is_object() ? std::format("{{ {} }}", text) : std::format("[{}]", text);
}

std::string MCJsonText::Written(const MCOrderedJson& value)
{
    return Laid(value, 0, 0, 0) + "\n";
}

bool MCJsonText::Same(const MCOrderedJson& a, const MCOrderedJson& b)
{
    if (a.is_object() && b.is_object())
    {
        return a.size() == b.size() && std::ranges::all_of(a.items(),
                                                           [&b](const auto& item)
                                                           {
                                                               const auto other = b.find(item.key());
                                                               return other != b.end() && Same(item.value(), *other);
                                                           });
    }

    if (a.is_array() && b.is_array())
    {
        return std::ranges::equal(a, b, Same);
    }

    return a == b;
}

std::vector<std::string> MCJsonText::Comments(std::string_view text)
{
    std::vector<std::string> comments;

    // One that isn't ended can't be told from what follows it.
    if (!Read(text).has_value())
    {
        return comments;
    }

    bool isInQuotes = false;

    for (size_t at = 0; at < text.size();)
    {
        if (!isInQuotes && IsComment(text, at))
        {
            const size_t end = CommentEnd(text, at);
            std::string comment(text.substr(at, end - at));
            std::erase(comment, '\r');
            comment.erase(comment.find_last_not_of(Spaces) + 1);
            comments.push_back(std::move(comment));
            at = end;
            continue;
        }

        // What a \ is before is no quote that ends the text.
        const bool isPair = isInQuotes && text[at] == '\\';
        isInQuotes = isInQuotes != (text[at] == '"');
        at += isPair ? 2 : 1;
    }

    return comments;
}

std::vector<std::string> MCJsonText::LostComments(std::string_view before, std::string_view after)
{
    std::vector<std::string> lost = Comments(before);

    for (const std::string& kept : Comments(after))
    {
        if (const auto same = std::ranges::find(lost, kept); same != lost.end())
        {
            lost.erase(same);
        }
    }

    return lost;
}

std::string MCJsonText::Changed(std::string_view text, const MCOrderedJson& before, const MCOrderedJson& after,
                                const MCChange& how)
{
    const bool isMoved = !how.Ordered.empty() && IsMoved(MemberOf(before, how.Ordered), MemberOf(after, how.Ordered));

    if (!text.empty() && Same(before, after) && !isMoved)
    {
        return std::string(text);
    }

    // Worked on with one kind of line end, and given back with the one most of its lines have.
    if (text.contains('\r'))
    {
        const auto lines = std::ranges::count(text, '\n');
        const auto returns = std::ranges::count(text, '\r');
        std::string plain(text);
        std::erase(plain, '\r');
        std::string changed = Changed(plain, before, after, how);

        if (returns * 2 <= lines)
        {
            return changed;
        }

        std::string windows;

        for (const char letter : changed)
        {
            windows += letter == '\n' ? WindowsLineEnd : std::string_view(&letter, 1);
        }

        return windows;
    }

    const std::expected<MCJsonNode, MCTextMistake> read = Read(text);

    if (!read.has_value() || read->Value.type() != after.type())
    {
        return Written(after);
    }

    return std::string(text.substr(0, read->Start)) +
           MCJsonEditor(text, isMoved ? how.Ordered : std::string_view(), how.IsAnother)
               .Value(*read, before, after, 0) +
           std::string(text.substr(read->End));
}
