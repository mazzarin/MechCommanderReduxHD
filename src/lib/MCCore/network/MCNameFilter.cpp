#include "stdafx.h"
#include "network/MCNameFilter.h"

#include "lib/MCFnvHash.h"
#include "network/MCNameWords.h"
#include "platform/MCServiceSignaling.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

namespace
{
    /// <summary>The marks that stand for a space in a name; between letters set apart, a star or a space too.</summary>
    constexpr std::string_view Separators = "._-";
    constexpr std::string_view BetweenLetters = " ._-*";
    /// <summary>The signs read as letters ("$" as s), and those that are also just signs at a word's end ("BOB!").</summary>
    constexpr std::string_view LetterSigns = "@$!";
    constexpr std::string_view EdgeSigns = "!|(/";
    /// <summary>The fewest single letters in a row read as a word ("x y z"): two are initials.</summary>
    constexpr size_t FewestSetApart = 3;
    /// <summary>A number at a word's end isn't its letters from this many digits; one may be ("n0").</summary>
    constexpr size_t NumberDigits = 2;
    /// <summary>A word's last digit is read as only a number too ("Bob7"), but these: e and a, they end everyday words so.</summary>
    constexpr std::string_view LastLetterDigits = "34";
    /// <summary>The most of a letter in a row the words keep (MCNameWords::KeptDoubled).</summary>
    constexpr size_t MostDoubled = 2;
    /// <summary>
    /// A letter with no plain one (a Cyrillic letter) is read as a small letter of its own, which no refused word has. It
    /// isn't left out: a surname's last letter gone may leave a word. Nor is it a digit: a number after it is whole.
    /// </summary>
    constexpr char UnknownLetter = '\2';
    /// <summary>The code points past Windows-1252's that are letters (Latin, Greek, Cyrillic and on); the rest are signs.</summary>
    constexpr uint32_t FirstOtherLetter = 0x100;
    constexpr uint32_t FirstOtherSign = 0x2000;
    /// <summary>
    /// The letters among those signs (kana, Chinese, Korean and the like, by Unicode's blocks): each is read as the space
    /// a sign is, and left out where a letter with no plain one is (<see cref="Unmixed"/>).
    /// </summary>
    constexpr char LaterLetter = '\4';
    constexpr std::pair<uint32_t, uint32_t> LaterLetters[] = {
        {0x2c00, 0x2dff}, {0x3041, 0xd7ff}, {0xf900, 0xfdff}, {0xfe70, 0xfefe}, {0xff66, 0xffdc}};
    /// <summary>
    /// The full-width letters (a Japanese keyboard types them), in the plain ones' order: each is read as its plain one,
    /// marked, as it has none where only plain letters go (<see cref="Unmixed"/>).
    /// </summary>
    constexpr std::pair<uint32_t, uint32_t> WideLetters{0xff21, 0xff5a};
    constexpr uint32_t WideFromPlain = 0xfee0;
    constexpr uint8_t WideMark = 0x80;
    /// <summary>Stands for a letter being left out (<see cref="Unmixed"/>).</summary>
    constexpr char LeftOut = '\5';
    /// <summary>
    /// The plain letters of those from <see cref="FirstOtherLetter"/> on that are Latin ones with an accent or a stroke
    /// (Unicode's Latin Extended-A: a Mac's held keys, Polish, Latvian and Turkish keyboards).
    /// </summary>
    constexpr std::string_view AccentedLetters =
        "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNn"
        "OoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    /// <summary>
    /// A control (a NUL, a line break): the chat leaves it out, and elsewhere it parts two words or a sign is drawn for it,
    /// so a name is read both ways (<see cref="FindIn"/>).
    /// </summary>
    constexpr char Control = '\3';
    constexpr std::pair<uint32_t, uint32_t> Controls[] = {{0x0, 0x1f}, {0x7f, 0x9f}};
    /// <summary>
    /// What a screen draws nothing for: the marks over the letter before them, and the characters Unicode has no glyph for
    /// (its Default_Ignorable_Code_Point: a soft hyphen, no-width characters, directions, fillers, a picture's variations,
    /// tags). The tags are there twice: SDL 3.4.12's SDL_StepUTF8 loses a bit of theirs, and gives C0000 on.
    /// </summary>
    constexpr std::pair<uint32_t, uint32_t> Unseen[] = {
        {0xad, 0xad},     {0x300, 0x36f},   {0x61c, 0x61c},     {0x115f, 0x1160},  {0x17b4, 0x17b5}, {0x180b, 0x180f},
        {0x200b, 0x200f}, {0x202a, 0x202e}, {0x2060, 0x206f},   {0x3164, 0x3164},  {0xfe00, 0xfe0f}, {0xfeff, 0xfeff},
        {0xffa0, 0xffa0}, {0xfff0, 0xfff8}, {0xc0000, 0xc0fff}, {0xe0000, 0xe0fff}};
    /// <summary>
    /// What a refused name's stand-in is numbered: from 20 to 87. Never a seat's number, nor 14, 18 or 88, which some would
    /// read as Nazi codes. Every 0.9.5 game gives a name the same number, so these never change.
    /// </summary>
    constexpr uint64_t FirstNumber = 20;
    constexpr uint64_t Numbers = 68;

    bool IsDigit(char c)
    {
        return c >= '0' && c <= '9';
    }

    bool IsUpper(char c)
    {
        return c >= 'A' && c <= 'Z';
    }

    bool IsLower(char c)
    {
        return (c >= 'a' && c <= 'z') || c == UnknownLetter;
    }

    char Lower(char c)
    {
        return IsUpper(c) ? static_cast<char>(c - 'A' + 'a') : c;
    }

    bool IsLetterOrDigit(char c)
    {
        return IsDigit(c) || IsUpper(c) || IsLower(c);
    }

    bool IsPlainLetter(char c)
    {
        return IsUpper(c) || (IsLower(c) && c != UnknownLetter);
    }

    /// <summary>A full-width letter (its <see cref="WideMark"/>).</summary>
    bool IsWide(char c)
    {
        return (static_cast<uint8_t>(c) & WideMark) != 0;
    }

    /// <summary>One of a name's letters, a sign that stands for one among them.</summary>
    bool IsNameLetter(char c)
    {
        return IsLetterOrDigit(c) || LetterSigns.contains(c);
    }

    /// <summary>One of a word's characters: a letter, or a sign read as one.</summary>
    bool IsWordCharacter(char c)
    {
        return IsNameLetter(c) || EdgeSigns.contains(c) || c == LaterLetter || IsWide(c);
    }

    /// <summary>A name as one of the ways it's read: its characters, and where each was in the name.</summary>
    struct MCReading
    {
        std::string Text;
        std::vector<size_t> At;

        void Add(char c, size_t at)
        {
            Text.push_back(c);
            At.push_back(at);
        }
    };

    /// <summary>A name's characters: where each starts in its UTF-8, and its plain letters (its first reading).</summary>
    struct MCNameLetters
    {
        std::string Name;
        std::vector<size_t> Starts;
        MCReading Plain;
    };

    /// <summary>A refused word in a name: its mark, and its first and last characters there.</summary>
    struct MCFound
    {
        MCNameMark Mark;
        size_t First;
        size_t Last;
    };

    /// <summary>
    /// <paramref name="point"/> as the check reads it: its plain letters, a space for a sign, nothing for what isn't seen,
    /// <see cref="Control"/>, or <see cref="LaterLetter"/>.
    /// </summary>
    std::string ReadAs(uint32_t point)
    {
        const auto holds = [&](const auto& range) { return point >= range.first && point <= range.second; };

        if (std::ranges::any_of(Controls, holds))
        {
            return std::string(1, Control);
        }

        if (std::ranges::any_of(Unseen, holds))
        {
            return {};
        }

        if (std::string plain = MCServicePlainLetters(point); !plain.empty())
        {
            return plain;
        }

        if (holds(WideLetters))
        {
            return std::string(1, static_cast<char>((point - WideFromPlain) | WideMark));
        }

        if (std::ranges::any_of(LaterLetters, holds))
        {
            return std::string(1, LaterLetter);
        }

        if (point < FirstOtherLetter || point >= FirstOtherSign)
        {
            return " ";
        }

        const size_t letter = point - FirstOtherLetter;
        return std::string(1, letter < AccentedLetters.size() ? AccentedLetters[letter] : UnknownLetter);
    }

    MCNameLetters LettersOf(std::string_view text)
    {
        MCNameLetters letters{.Name = MCFileSystem::MendUtf8(text), .Starts = {}, .Plain = {}};
        const char* at = letters.Name.data();
        size_t left = letters.Name.size();

        while (left > 0)
        {
            const char* start = at;
            const uint32_t point = SDL_StepUTF8(&at, &left);

            // SDL stops at a NUL without passing it, but what's after it may be drawn (MCMcoApi has a sign for a NUL).
            if (at == start)
            {
                at++;
                left--;
            }

            for (const char plain : ReadAs(point))
            {
                letters.Plain.Add(plain, letters.Starts.size());
            }

            letters.Starts.push_back(static_cast<size_t>(start - letters.Name.data()));
        }

        return letters;
    }

    /// <summary>
    /// Where the run of single letters set apart that starts at <paramref name="at"/> has its letters ("x.y.z"); fewer
    /// than <see cref="FewestSetApart"/>: it isn't one.
    /// </summary>
    std::vector<size_t> SetApartFrom(std::string_view text, size_t at)
    {
        std::vector<size_t> letters{at};

        while (true)
        {
            const size_t next = text.find_first_not_of(BetweenLetters, letters.back() + 1);
            const bool apart = next != std::string_view::npos && next > letters.back() + 1;

            if (!apart || !IsNameLetter(text[next]) || (next + 1 < text.size() && IsNameLetter(text[next + 1])))
            {
                return letters;
            }

            letters.push_back(next);
        }
    }

    /// <summary>
    /// <paramref name="from"/> with letters set apart as one word. Two words next to each other are never read as one.
    /// </summary>
    MCReading Joined(const MCReading& from)
    {
        MCReading joined;

        for (size_t i = 0; i < from.Text.size(); i++)
        {
            if (IsNameLetter(from.Text[i]) && (i == 0 || !IsNameLetter(from.Text[i - 1])))
            {
                if (const std::vector<size_t> letters = SetApartFrom(from.Text, i); letters.size() >= FewestSetApart)
                {
                    for (const size_t letter : letters)
                    {
                        joined.Add(from.Text[letter], from.At[letter]);
                    }

                    i = letters.back();
                    continue;
                }
            }

            joined.Add(from.Text[i], from.At[i]);
        }

        return joined;
    }

    /// <summary>Runs <paramref name="each"/> on each word of <paramref name="text"/> (its first character, and past its last).</summary>
    template <typename Each> void ForEachWord(const std::string& text, Each each)
    {
        for (size_t start = 0; start < text.size(); start++)
        {
            if (!IsWordCharacter(text[start]))
            {
                continue;
            }

            size_t end = start;

            while (end < text.size() && IsWordCharacter(text[end]))
            {
                end++;
            }

            each(start, end);
            start = end;
        }
    }

    void Blank(std::string& text, size_t from, size_t to)
    {
        std::fill(text.begin() + static_cast<std::ptrdiff_t>(from), text.begin() + static_cast<std::ptrdiff_t>(to),
                  ' ');
    }

    MCReading Without(const MCReading& from, char left)
    {
        MCReading without;

        for (size_t i = 0; i < from.Text.size(); i++)
        {
            if (from.Text[i] != left)
            {
                without.Add(from.Text[i], from.At[i]);
            }
        }

        return without;
    }

    /// <summary><paramref name="from"/> with a space for each <paramref name="mark"/>.</summary>
    MCReading Parted(MCReading from, char mark)
    {
        std::ranges::replace(from.Text, mark, ' ');
        return from;
    }

    /// <summary>
    /// <paramref name="from"/> as it's read with every letter: a space for each <see cref="LaterLetter"/>, a full-width one
    /// as its plain one.
    /// </summary>
    MCReading Whole(const MCReading& from)
    {
        MCReading whole = Parted(from, LaterLetter);
        std::ranges::transform(whole.Text, whole.Text.begin(), [](char c)
                               { return IsWide(c) ? static_cast<char>(static_cast<uint8_t>(c) ^ WideMark) : c; });
        return whole;
    }

    /// <summary>
    /// <paramref name="from"/> without the letters that have no plain one, in each word that has plain ones too: where only
    /// plain letters go (an older game, the games service, the chat), the word goes without them, and a refused one may be
    /// what's left. A word all of another alphabet keeps its letters: it's a name in one.
    /// </summary>
    MCReading Unmixed(MCReading from)
    {
        ForEachWord(from.Text,
                    [&](size_t start, size_t end)
                    {
                        const auto word = std::span(from.Text).subspan(start, end - start);

                        if (std::ranges::any_of(word, IsPlainLetter))
                        {
                            std::ranges::replace_if(
                                word, [](char c) { return c == UnknownLetter || c == LaterLetter || IsWide(c); },
                                LeftOut);
                        }
                    });
        return Whole(Without(from, LeftOut));
    }

    /// <summary>
    /// <paramref name="from"/> with its dots, underscores and hyphens as the spaces they stand for, and no number alone:
    /// it isn't read as letters.
    /// </summary>
    MCReading Spaced(MCReading from)
    {
        std::ranges::replace_if(from.Text, [](char c) { return Separators.contains(c); }, ' ');
        ForEachWord(from.Text,
                    [&](size_t start, size_t end)
                    {
                        if (std::all_of(from.Text.begin() + static_cast<std::ptrdiff_t>(start),
                                        from.Text.begin() + static_cast<std::ptrdiff_t>(end), IsDigit))
                        {
                            Blank(from.Text, start, end);
                        }
                    });
        return from;
    }

    /// <summary>
    /// How many characters at one end of a word aren't its own, its characters read from that end (<paramref name="from"/>
    /// to <paramref name="to"/>): its signs and its numbers, a lone digit left as it may be a letter.
    /// </summary>
    template <typename Iterator> size_t NotItsOwn(Iterator from, Iterator to)
    {
        Iterator at = from;

        while (at != to)
        {
            const Iterator past = std::find_if_not(at, to, IsDigit);

            if (static_cast<size_t>(past - at) >= NumberDigits)
            {
                at = past;
            }
            else if (past == at && EdgeSigns.contains(*at))
            {
                ++at;
            }
            else
            {
                break;
            }
        }

        return static_cast<size_t>(at - from);
    }

    /// <summary>
    /// <paramref name="from"/> with each word on its own: without the signs and numbers at its ends ("Bob88!"), and a word
    /// inside another set apart where its capital starts it ("BigBob").
    /// </summary>
    MCReading Bare(MCReading from)
    {
        ForEachWord(from.Text,
                    [&](size_t start, size_t end)
                    {
                        const auto first = from.Text.begin() + static_cast<std::ptrdiff_t>(start);
                        const auto past = from.Text.begin() + static_cast<std::ptrdiff_t>(end);
                        const size_t before = NotItsOwn(first, past);
                        const size_t after =
                            NotItsOwn(std::make_reverse_iterator(past), std::make_reverse_iterator(first));
                        Blank(from.Text, start, start + before);
                        Blank(from.Text, end - after, end);
                    });
        MCReading bare;

        for (size_t i = 0; i < from.Text.size(); i++)
        {
            bare.Add(from.Text[i], from.At[i]);

            if (IsLower(from.Text[i]) && i + 1 < from.Text.size() && IsUpper(from.Text[i + 1]))
            {
                bare.Add(' ', from.At[i]);
            }
        }

        return bare;
    }

    /// <summary>
    /// <paramref name="own"/> (<see cref="Bare"/>'s) with no word's last digit, but one that may well be its last letter
    /// (<see cref="LastLetterDigits"/>).
    /// </summary>
    MCReading Numberless(MCReading own)
    {
        ForEachWord(own.Text,
                    [&](size_t start, size_t end)
                    {
                        const size_t last = end - 1;
                        const char digit = own.Text[last];

                        if (last > start && IsDigit(digit) && !IsDigit(own.Text[last - 1]) &&
                            !LastLetterDigits.contains(digit))
                        {
                            Blank(own.Text, last, end);
                        }
                    });
        return own;
    }

    /// <summary>
    /// <paramref name="text"/> with <paramref name="letter"/> of each character, no more than <paramref name="most"/> (of
    /// the letter) in a row; each one's place is its place in <paramref name="text"/>.
    /// </summary>
    template <typename Letter, typename Most> MCReading Folded(std::string_view text, Letter letter, Most most)
    {
        MCReading folded;
        char last = 0;
        size_t run = 0;

        for (size_t i = 0; i < text.size(); i++)
        {
            const char c = letter(text[i]);
            run = c == last ? run + 1 : 1;
            last = c;

            if (run <= most(c))
            {
                folded.Add(c, i);
            }
        }

        return folded;
    }

    /// <summary>Whether a word starts or ends before <paramref name="at"/> (a letter or digit on one side only).</summary>
    bool IsEdge(std::string_view text, size_t at)
    {
        const bool before = at > 0 && IsLetterOrDigit(text[at - 1]);
        const bool after = at < text.size() && IsLetterOrDigit(text[at]);
        return before != after;
    }

    /// <summary>Whether <paramref name="word"/> is in <paramref name="text"/> at <paramref name="at"/>.</summary>
    bool IsAt(const MCNameWords::MCWord& word, std::string_view text, size_t at)
    {
        return std::ranges::equal(word.Text, text.substr(at, word.Text.size()), [](char wanted, char c)
                                  { return wanted == MCNameWords::AnyLetter || wanted == c; }) &&
               (!word.AtStart || IsEdge(text, at)) && (!word.AtEnd || IsEdge(text, at + word.Text.size()));
    }

    /// <summary>The letter the list reads <paramref name="c"/> as (MCNameWords::PlainLetters).</summary>
    char ListLetter(char c)
    {
        return c == UnknownLetter ? c : MCNameWords::PlainLetters[static_cast<size_t>(c - ' ')];
    }

    /// <summary>Adds the list's words in <paramref name="reading"/> to <paramref name="found"/>, but those inside a text it allows.</summary>
    void FindWords(const MCReading& reading, std::vector<MCFound>& found)
    {
        const MCReading spelt =
            Folded(reading.Text, Lower, [](char c) { return c == ' ' ? size_t{1} : std::string::npos; });
        std::vector<std::pair<size_t, size_t>> allowed;

        for (const std::string_view text : MCNameWords::Allowed)
        {
            for (size_t at = spelt.Text.find(text); at != std::string::npos;
                 at = spelt.Text.find(text, at + text.size()))
            {
                allowed.emplace_back(spelt.At[at], spelt.At[at + text.size() - 1]);
            }
        }

        const MCReading plain = Folded(reading.Text, ListLetter, [](char c)
                                       { return MCNameWords::KeptDoubled.contains(c) ? MostDoubled : size_t{1}; });

        for (const MCNameWords::MCWord& word : MCNameWords::Refused)
        {
            for (size_t at = 0; at + word.Text.size() <= plain.Text.size(); at++)
            {
                if (!IsAt(word, plain.Text, at))
                {
                    continue;
                }

                const size_t first = plain.At[at];
                const size_t last = plain.At[at + word.Text.size() - 1];

                if (std::ranges::none_of(allowed,
                                         [&](const auto& text) { return text.first <= first && last <= text.second; }))
                {
                    found.push_back({word.Mark, reading.At[first], reading.At[last]});
                }
            }
        }
    }

    /// <summary>
    /// Adds the slurs looked for as typed (number codes above all) in <paramref name="reading"/> to
    /// <paramref name="found"/>: never inside a longer number, nor a longer word.
    /// </summary>
    void FindTyped(const MCReading& reading, std::vector<MCFound>& found)
    {
        const MCReading typed = Folded(
            reading.Text, [](char c) { return IsLetterOrDigit(c) ? Lower(c) : ' '; },
            [](char c) { return c == ' ' ? size_t{1} : std::string::npos; });
        const auto alike = [](char a, char b) { return IsDigit(a) ? IsDigit(b) : IsLower(b); };

        for (const std::string_view word : MCNameWords::Typed)
        {
            for (size_t at = typed.Text.find(word); at != std::string::npos; at = typed.Text.find(word, at + 1))
            {
                const size_t past = at + word.size();
                const bool startsInside = at > 0 && alike(word.front(), typed.Text[at - 1]);
                const bool endsInside = past < typed.Text.size() && alike(word.back(), typed.Text[past]);

                if (!startsInside && !endsInside)
                {
                    found.push_back({MCNameMark::Slur, reading.At[typed.At[at]], reading.At[typed.At[past - 1]]});
                }
            }
        }
    }

    /// <summary>
    /// Adds the refused words in <paramref name="name"/> to <paramref name="found"/>, read as it is and with its letters set
    /// apart joined.
    /// </summary>
    void FindRead(const MCReading& name, std::vector<MCFound>& found)
    {
        const auto read = [&](const MCReading& reading)
        {
            FindTyped(reading, found);
            const MCReading spaced = Spaced(reading);
            const MCReading bare = Bare(spaced);
            FindWords(spaced, found);

            if (bare.Text != spaced.Text)
            {
                FindWords(bare, found);
            }

            if (const MCReading numberless = Numberless(bare); numberless.Text != bare.Text)
            {
                FindWords(numberless, found);
            }
        };

        read(name);

        if (const MCReading joined = Joined(name); joined.Text != name.Text)
        {
            read(joined);
        }
    }

    /// <summary>
    /// The refused words in a name; one with controls read with a space for each and then without them, and one with other
    /// alphabets' letters in its words with them and then without (<see cref="Unmixed"/>).
    /// </summary>
    std::vector<MCFound> FindIn(const MCNameLetters& letters)
    {
        const MCReading& name = letters.Plain;
        std::vector<MCFound> found;
        std::vector<MCFound> unmixed;
        const auto read = [&](const MCReading& way)
        {
            const MCReading whole = Whole(way);
            FindRead(whole, found);

            if (const MCReading plain = Unmixed(way); plain.Text != whole.Text)
            {
                FindRead(plain, unmixed);
            }
        };

        const MCReading parted = Parted(name, Control);
        read(parted);

        if (parted.Text != name.Text)
        {
            read(Without(name, Control));
        }

        // Its slurs alone: swearing is refused only as a public game's name, which goes to the games service without them,
        // and is checked there as it arrives (an Igbo word swears so). And only if one is what's sent: an accented letter
        // Windows-1252 lacks is left out there too, so a Serbian surname half in each of its alphabets isn't one.
        const auto isSlur = [](const MCFound& word) { return word.Mark == MCNameMark::Slur; };

        if (std::ranges::any_of(unmixed, isSlur) &&
            std::ranges::any_of(FindIn(LettersOf(MCServiceName(letters.Name, std::string::npos, {}))), isSlur))
        {
            std::ranges::copy_if(unmixed, std::back_inserter(found), isSlur);
        }

        return found;
    }

    /// <summary>
    /// The name a refused <paramref name="name"/> gives way to: <paramref name="kind"/> and a number from its plain
    /// letters, by a hash that is the same on Windows and the Mac (std::hash isn't).
    /// </summary>
    std::string StandIn(std::string_view kind, std::string_view name)
    {
        uint64_t hash = MCFnvHash::Basis;

        for (const char c : MCServiceName(name, std::string::npos, {}))
        {
            MCFnvHash::Mix(hash, static_cast<uint8_t>(c));
        }

        return std::format("{} {}", kind, FirstNumber + hash % Numbers);
    }
}

namespace MCNameFilter
{
    std::optional<MCNameMark> MarkOf(std::string_view name)
    {
        const std::vector<MCFound> found = FindIn(LettersOf(name));

        if (found.empty())
        {
            return std::nullopt;
        }

        return std::ranges::contains(found, MCNameMark::Slur, &MCFound::Mark) ? MCNameMark::Slur : MCNameMark::Swearing;
    }

    bool HoldsSlur(std::string_view name)
    {
        return MarkOf(name) == MCNameMark::Slur;
    }

    std::string PlayerName(std::string_view name)
    {
        return HoldsSlur(name) ? StandIn("PLAYER", name) : std::string(name);
    }

    std::string GameName(std::string_view name)
    {
        return HoldsSlur(name) ? StandIn("GAME", name) : std::string(name);
    }

    std::string Starred(std::string_view text)
    {
        const MCNameLetters letters = LettersOf(text);
        std::vector<bool> starred(letters.Starts.size());
        bool any = false;

        for (const MCFound& found : FindIn(letters))
        {
            if (found.Mark == MCNameMark::Slur)
            {
                any = true;
                std::fill(starred.begin() + static_cast<std::ptrdiff_t>(found.First),
                          starred.begin() + static_cast<std::ptrdiff_t>(found.Last) + 1, true);
            }
        }

        if (!any)
        {
            return std::string(text);
        }

        std::string out;

        for (size_t i = 0; i < letters.Starts.size(); i++)
        {
            const size_t end = i + 1 < letters.Starts.size() ? letters.Starts[i + 1] : letters.Name.size();
            out += starred[i] ? std::string(1, '*') : letters.Name.substr(letters.Starts[i], end - letters.Starts[i]);
        }

        return out;
    }
}
