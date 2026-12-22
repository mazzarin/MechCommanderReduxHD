#include "stdafx.h"
#include "save/MCSaveText.h"

#include <charconv>

namespace
{
    constexpr std::string_view HexDigits = "0123456789abcdef";
    constexpr int HexBase = 16;
    constexpr size_t RealDigits = 8;

    /// <summary>The characters a word can't hold, and the one that stands before such a character's two digits.</summary>
    constexpr char Escape = '%';
    constexpr std::string_view Escaped = " %\r\n";

    std::optional<uint8_t> HexValue(char digit)
    {
        const size_t value = HexDigits.find(digit);
        return value != std::string_view::npos ? std::optional(static_cast<uint8_t>(value)) : std::nullopt;
    }

    template <typename T> bool TakeNumber(std::string_view& text, T& value)
    {
        const std::string_view word = MCSaveText::Word(text);
        T read{};
        const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), read);

        if (word.empty() || error != std::errc{} || end != word.data() + word.size())
        {
            return false;
        }

        value = read;
        return true;
    }

    template <typename T> void PutNumber(std::string& text, T value)
    {
        std::array<char, 24> digits{};
        const auto [end, error] = std::to_chars(digits.data(), digits.data() + digits.size(), value);
        MCSaveText::PutWord(text, std::string_view(digits.data(), end));
    }
}

namespace
{
    /// <summary>The longest field name the reports carry.</summary>
    constexpr size_t MostFieldReported = 80;
    /// <summary>The longest name and number a part of either has.</summary>
    constexpr size_t MostNameChars = 48;
    constexpr size_t MostNumberDigits = 8;
    /// <summary>What a section or field part of no shape of the save's own is reported as.</summary>
    constexpr std::string_view OtherSection = "other";
    constexpr std::string_view OtherPart = "?";
    /// <summary>A script variable's type line's ending (MCSaveScripts).</summary>
    constexpr std::string_view TypeEnding = ":type";

    bool IsDigits(std::string_view text, size_t most)
    {
        return !text.empty() && text.size() <= most &&
               std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
    }

    bool IsHex(std::string_view text, size_t most)
    {
        return !text.empty() && text.size() <= most &&
               std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    /// <summary>Letters, digits and _, not first a digit: a name in the save's code or a script's.</summary>
    bool IsName(std::string_view text)
    {
        const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
        return !text.empty() && text.size() <= MostNameChars && letter(text.front()) &&
               std::ranges::all_of(text, [&letter](char c) { return letter(c) || (c >= '0' && c <= '9'); });
    }

    /// <summary>
    /// The sections the game writes (save/MCSaveFields*.cpp, MCSaveScripts.cpp, MCBattleSave.cpp), and those it writes
    /// a number after. A section of a later build's is "other" until it's added here.
    /// </summary>
    constexpr auto SectionNames = std::to_array<std::string_view>(
        {"battle",  "brain schedule", "camera",  "contacts",       "craters",        "doors",         "fires",
         "frame",   "lists",          "mission", "movement map",   "music",          "numbers",       "object map",
         "objects", "page",           "paths",   "reserved cells", "script mission", "script timers", "scripts",
         "seen",    "sensors",        "trains",  "mission's own"});
    constexpr auto NumberedSectionNames = std::to_array<std::string_view>(
        {"commander", "contact", "group", "pilot", "script pilot", "sensor", "team", "train"});
    /// <summary>A script library's section: its file's name after it, never reported.</summary>
    constexpr std::string_view LibrarySection = "script library";

    /// <summary>A number, or two with a dot between ("group 2.1").</summary>
    bool IsNumbering(std::string_view text)
    {
        const size_t dot = text.find('.');
        return dot == std::string_view::npos ? IsDigits(text, MostNumberDigits)
                                             : IsDigits(text.substr(0, dot), MostNumberDigits) &&
                                                   IsDigits(text.substr(dot + 1), MostNumberDigits);
    }

    /// <summary>An object's key ("part:2a4", "part:2a4:2", "made:12": MCBattleSave's).</summary>
    bool IsObjectKey(std::string_view text)
    {
        constexpr std::string_view Part = "part:";
        constexpr std::string_view Made = "made:";
        constexpr size_t MostPartDigits = 8;

        if (text.starts_with(Made))
        {
            return IsDigits(text.substr(Made.size()), MostNumberDigits);
        }

        if (!text.starts_with(Part))
        {
            return false;
        }

        const std::string_view rest = text.substr(Part.size());
        const size_t colon = rest.find(':');
        return colon == std::string_view::npos
                   ? IsHex(rest, MostPartDigits)
                   : IsHex(rest.substr(0, colon), MostPartDigits) && IsDigits(rest.substr(colon + 1), MostNumberDigits);
    }
}

auto MCSaveFaultName(MCSaveFault fault) -> std::string_view
{
    switch (fault)
    {
        case MCSaveFault::OtherUnits:
            return "otherUnits";
        case MCSaveFault::ObjectLine:
            return "objectLine";
        case MCSaveFault::NoObject:
            return "noObject";
        case MCSaveFault::Unread:
            return "unread";
        case MCSaveFault::DoesntFit:
            return "doesntFit";
        case MCSaveFault::DoesntAgree:
            return "doesntAgree";
        case MCSaveFault::TooMany:
            return "tooMany";
        case MCSaveFault::OtherType:
            return "otherType";
        case MCSaveFault::OtherSize:
            return "otherSize";
        case MCSaveFault::Timer:
            return "timer";
    }

    return "unread";
}

auto MCSaveFailureAt(MCSaveFault fault, std::string_view section, std::string_view field, std::string why)
    -> MCSaveFailure
{
    return {.Fault = fault,
            .Section = MCSaveReportSection(section),
            .Field = MCSaveReportField(field),
            .Why = std::move(why)};
}

auto MCSaveReportSection(std::string_view section) -> std::string
{
    if (std::ranges::contains(SectionNames, section) || IsObjectKey(section))
    {
        return std::string(section);
    }

    if (section.starts_with(LibrarySection) && section.substr(LibrarySection.size()).starts_with(' '))
    {
        return std::string(LibrarySection);
    }

    // A name and a numbering ("pilot 3", "script pilot 2", "group 2.1").
    const size_t space = section.rfind(' ');
    const bool numbered = space != std::string_view::npos &&
                          std::ranges::contains(NumberedSectionNames, section.substr(0, space)) &&
                          IsNumbering(section.substr(space + 1));
    return numbered ? std::string(section) : std::string(OtherSection);
}

auto MCSaveReportVersion(std::string_view version) -> std::string
{
    // A release's three numbers, then its build's in brackets as a build shows it (MC_VERSION_SHOWN, "0.9.2 (2950)").
    constexpr size_t MostReleaseDigits = 4;
    constexpr size_t MostBuildDigits = 7;
    constexpr size_t ReleaseNumbers = 3;
    constexpr std::string_view BuildOpen = " (";
    constexpr std::string_view BuildClose = ")";

    if (version.empty())
    {
        return {};
    }

    const size_t open = version.find(BuildOpen);
    const std::string_view build = open != std::string_view::npos ? version.substr(open + BuildOpen.size()) : "";
    const bool built =
        open == std::string_view::npos ||
        (build.ends_with(BuildClose) && IsDigits(build.substr(0, build.size() - BuildClose.size()), MostBuildDigits));
    size_t numbers = 0;
    bool release = true;

    for (std::string_view rest = version.substr(0, open); release; numbers++)
    {
        const size_t dot = rest.find('.');
        release = IsDigits(rest.substr(0, dot), MostReleaseDigits);

        if (dot == std::string_view::npos)
        {
            numbers++;
            break;
        }

        rest = rest.substr(dot + 1);
    }

    return built && release && numbers == ReleaseNumbers ? std::string(version) : std::string(OtherSection);
}

auto MCSaveReportCommit(std::string_view commit) -> std::string
{
    // A commit's hash, as short as git shows one and no longer than whole: fewer hex letters could spell a word.
    constexpr size_t LeastCommitChars = 7;
    constexpr size_t MostCommitChars = 40;

    if (commit.empty())
    {
        return {};
    }

    return commit.size() >= LeastCommitChars && IsHex(commit, MostCommitChars) ? std::string(commit)
                                                                               : std::string(OtherSection);
}

auto MCSaveReportField(std::string_view field) -> std::string
{
    // An [objects] line's: the object's key.
    if (IsObjectKey(field))
    {
        return std::string(field);
    }

    std::string reported;

    for (std::string_view rest = field;;)
    {
        const size_t dot = rest.find('.');
        std::string_view part = rest.substr(0, dot);
        const std::string_view name =
            part.ends_with(TypeEnding) ? part.substr(0, part.size() - TypeEnding.size()) : part;
        const bool fits = IsName(name) || (name.size() == part.size() && IsDigits(part, MostNumberDigits));

        if (!reported.empty())
        {
            reported += '.';
        }

        reported += fits ? part : OtherPart;

        if (dot == std::string_view::npos)
        {
            break;
        }

        rest = rest.substr(dot + 1);
    }

    // Cut short, it ends in a whole part.
    if (reported.size() > MostFieldReported)
    {
        const size_t cut = reported.rfind('.', MostFieldReported);
        reported.resize(cut != std::string::npos ? cut : MostFieldReported);
    }

    return reported;
}

auto MCSaveWriter::Section(std::string_view name) -> void
{
    _Text += '[';
    _Text += name;
    _Text += "]\n";
}

auto MCSaveWriter::Line(std::string_view name, std::string_view value) -> void
{
    _Text += name;
    _Text += '=';
    _Text += value;
    _Text += '\n';
}

MCSaveReader::MCSaveReader(std::string_view text) : _Length(text.size())
{
    _Lines.reserve(static_cast<size_t>(std::ranges::count(text, '\n')));

    while (!text.empty())
    {
        const std::string_view line = text.substr(0, text.find('\n'));
        text.remove_prefix(std::min(text.size(), line.size() + 1));

        if (line.size() >= 2 && line.front() == '[' && line.back() == ']')
        {
            _Sections.push_back(
                {.Name = line.substr(1, line.size() - 2), .First = _Lines.size(), .End = _Lines.size()});
            // A name's first section stays its own.
            _ByName.try_emplace(_Sections.back().Name, _Sections.size() - 1);
            continue;
        }

        const size_t equals = line.find('=');

        if (equals == std::string_view::npos || _Sections.empty())
        {
            continue;
        }

        _Lines.push_back({.Name = line.substr(0, equals), .Value = line.substr(equals + 1)});
        _Sections.back().End = _Lines.size();
    }
}

auto MCSaveReader::Section(std::string_view name) -> bool
{
    const auto found = _ByName.find(name);

    if (found == _ByName.end())
    {
        _First = _End = _Next = 0;
        return false;
    }

    _First = _Sections[found->second].First;
    _End = _Sections[found->second].End;
    _Next = _First;
    return true;
}

auto MCSaveReader::Lines(std::string_view name) -> std::vector<std::pair<std::string_view, std::string_view>>
{
    std::vector<std::pair<std::string_view, std::string_view>> lines;

    if (Section(name))
    {
        for (size_t i = _First; i < _End; i++)
        {
            _Lines[i].Read = true;
            lines.emplace_back(_Lines[i].Name, _Lines[i].Value);
        }
    }

    return lines;
}

auto MCSaveReader::Find(std::string_view name) -> std::optional<std::string_view>
{
    const size_t count = _End - _First;

    for (size_t i = 0; i < count; i++)
    {
        const size_t at = _First + (_Next - _First + i) % count;

        if (_Lines[at].Name == name)
        {
            _Lines[at].Read = true;
            _Next = at + 1;
            return _Lines[at].Value;
        }
    }

    return std::nullopt;
}

auto MCSaveReader::Unread() const -> std::vector<std::string>
{
    std::vector<std::string> unread;

    for (const MCSection& section : _Sections)
    {
        for (size_t i = section.First; i < section.End; i++)
        {
            if (!_Lines[i].Read)
            {
                unread.push_back(std::format("{}: {}", section.Name, _Lines[i].Name));
            }
        }
    }

    return unread;
}

namespace MCSaveText
{
    auto Word(std::string_view& text) -> std::string_view
    {
        const std::string_view word = text.substr(0, text.find(' '));
        text.remove_prefix(std::min(text.size(), word.size() + 1));
        return word;
    }

    auto PutWord(std::string& text, std::string_view word) -> void
    {
        if (!text.empty())
        {
            text += ' ';
        }

        text += word;
    }

    auto Put(std::string& text, int64_t value) -> void
    {
        PutNumber(text, value);
    }

    auto Take(std::string_view& text, int64_t& value) -> bool
    {
        return TakeNumber(text, value);
    }

    auto Put(std::string& text, uint64_t value) -> void
    {
        PutNumber(text, value);
    }

    auto Take(std::string_view& text, uint64_t& value) -> bool
    {
        return TakeNumber(text, value);
    }

    auto Put(std::string& text, float value) -> void
    {
        std::array<char, RealDigits> digits{};
        auto bits = std::bit_cast<uint32_t>(value);

        for (size_t i = digits.size(); i-- > 0; bits /= HexBase)
        {
            digits[i] = HexDigits[bits % HexBase];
        }

        PutWord(text, std::string_view(digits.data(), digits.size()));
    }

    auto Take(std::string_view& text, float& value) -> bool
    {
        const std::string_view word = Word(text);
        uint32_t bits = 0;
        const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), bits, HexBase);

        if (word.size() != RealDigits || error != std::errc{} || end != word.data() + word.size())
        {
            return false;
        }

        value = std::bit_cast<float>(bits);
        return true;
    }

    auto Put(std::string& text, const MCVector2D& value) -> void
    {
        Put(text, value.X);
        Put(text, value.Y);
    }

    auto Take(std::string_view& text, MCVector2D& value) -> bool
    {
        return Take(text, value.X) && Take(text, value.Y);
    }

    auto Put(std::string& text, const MCVector3D& value) -> void
    {
        Put(text, value.X);
        Put(text, value.Y);
        Put(text, value.Z);
    }

    auto Take(std::string_view& text, MCVector3D& value) -> bool
    {
        return Take(text, value.X) && Take(text, value.Y) && Take(text, value.Z);
    }

    auto Put(std::string& text, const MCFrameOfRef& value) -> void
    {
        Put(text, value.I);
        Put(text, value.J);
        Put(text, value.K);
    }

    auto Take(std::string_view& text, MCFrameOfRef& value) -> bool
    {
        return Take(text, value.I) && Take(text, value.J) && Take(text, value.K);
    }

    auto Put(std::string& text, const std::string& value) -> void
    {
        if (value.empty())
        {
            PutWord(text, std::string_view(&Escape, 1));
            return;
        }

        PutWord(text, {});

        for (const char letter : value)
        {
            if (Escaped.contains(letter))
            {
                text += Escape;
                text += HexDigits[static_cast<uint8_t>(letter) / HexBase];
                text += HexDigits[static_cast<uint8_t>(letter) % HexBase];
            }
            else
            {
                text += letter;
            }
        }
    }

    auto Take(std::string_view& text, std::string& value) -> bool
    {
        const std::string_view word = Word(text);

        if (word.empty())
        {
            return false;
        }

        std::string read;

        for (size_t i = 0; i < word.size() && word.size() > 1; i++)
        {
            if (word[i] != Escape)
            {
                read += word[i];
                continue;
            }

            const std::optional<uint8_t> high = i + 2 < word.size() ? HexValue(word[i + 1]) : std::nullopt;
            const std::optional<uint8_t> low = i + 2 < word.size() ? HexValue(word[i + 2]) : std::nullopt;

            if (!high || !low)
            {
                return false;
            }

            read += static_cast<char>(*high * HexBase + *low);
            i += 2;
        }

        if (word.size() == 1 && word.front() != Escape)
        {
            read = word;
        }

        value = std::move(read);
        return true;
    }

    auto Hex(std::span<const uint8_t> bytes) -> std::string
    {
        std::string text;
        text.reserve(bytes.size() * 2);

        for (const uint8_t byte : bytes)
        {
            text += HexDigits[byte / HexBase];
            text += HexDigits[byte % HexBase];
        }

        return text;
    }

    auto TakeHex(std::string_view& text, std::span<uint8_t> bytes) -> bool
    {
        const std::string_view word = Word(text);

        if (word.size() != bytes.size() * 2)
        {
            return false;
        }

        for (size_t i = 0; i < bytes.size(); i++)
        {
            const std::optional<uint8_t> high = HexValue(word[i * 2]);
            const std::optional<uint8_t> low = HexValue(word[i * 2 + 1]);

            if (!high || !low)
            {
                return false;
            }

            bytes[i] = static_cast<uint8_t>(*high * HexBase + *low);
        }

        return true;
    }
}
