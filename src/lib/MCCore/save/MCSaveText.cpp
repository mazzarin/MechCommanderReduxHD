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
