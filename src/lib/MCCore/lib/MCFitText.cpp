// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "lib/MCFitText.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <set>

namespace
{
    constexpr std::string_view Blanks = " \t\r\n";
    /// <summary>The line that ends a FIT file, in any capitals.</summary>
    constexpr std::string_view FitEnd = "FITend";
    constexpr std::string_view Comment = "//";

    std::string_view Trimmed(std::string_view text)
    {
        const size_t first = text.find_first_not_of(Blanks);
        return first == std::string_view::npos ? std::string_view()
                                               : text.substr(first, text.find_last_not_of(Blanks) - first + 1);
    }

    bool SameWord(std::string_view a, std::string_view b)
    {
        const auto lower = [](char letter) { return std::tolower(static_cast<unsigned char>(letter)); };
        return std::ranges::equal(a, b, {}, lower, lower);
    }

    /// <summary>The block a line starts ("[Header]": Header); none for another line.</summary>
    std::optional<std::string_view> BlockOf(std::string_view line)
    {
        const size_t end = line.find(']');
        return line.starts_with('[') && end != std::string_view::npos ? std::optional(line.substr(1, end - 1))
                                                                      : std::nullopt;
    }

    /// <summary>The entry a line sets ("ul NumMechs = 0": NumMechs); empty for another line.</summary>
    std::string_view NameOf(std::string_view line)
    {
        const std::string_view text = Trimmed(line);
        const size_t type = text.find_first_of(Blanks);
        const size_t equals = text.find('=');
        const bool isEntry = !text.starts_with(Comment) && type != std::string_view::npos &&
                             equals != std::string_view::npos && type < equals;
        return isEntry ? Trimmed(text.substr(type, equals - type)) : std::string_view();
    }

    /// <summary>The value a line sets.</summary>
    std::string_view ValueOf(std::string_view line)
    {
        constexpr char Quote = '"';
        std::string_view value = Trimmed(line.substr(line.find('=') + 1));

        if (value.starts_with(Quote))
        {
            value.remove_prefix(1);
            return value.substr(0, value.find(Quote));
        }

        return Trimmed(value.substr(0, value.find(Comment)));
    }

    /// <summary>What a line has of a value: all of it but a comment after it.</summary>
    std::string_view WrittenIn(std::string_view text)
    {
        constexpr char Quote = '"';
        const std::string_view value = Trimmed(text);

        if (value.starts_with(Quote))
        {
            const size_t end = value.find(Quote, 1);
            return value.substr(0, end == std::string_view::npos ? end : end + 1);
        }

        return Trimmed(value.substr(0, value.find(Comment)));
    }

    /// <summary>How many values a list has by its type ("uc[256]"); 0 for an entry of one value.</summary>
    size_t ListedIn(std::string_view line)
    {
        const std::string_view type = Trimmed(line).substr(0, Trimmed(line).find_first_of(Blanks));
        const size_t start = type.find('[');
        size_t count = 0;

        if (start != std::string_view::npos)
        {
            // What isn't a number leaves 0.
            std::from_chars(type.data() + start + 1, type.data() + type.size(), count);
        }

        return count;
    }

    /// <summary>How many values <paramref name="written"/> has: what blanks and commas part, as the game reads a list.</summary>
    size_t ValuesIn(std::string_view written)
    {
        constexpr std::string_view Between = " \t,";
        size_t count = 0;

        for (size_t at = written.find_first_not_of(Between); at != std::string_view::npos;
             at = written.find_first_not_of(Between, std::min(written.find_first_of(Between, at), written.size())))
        {
            count++;
        }

        return count;
    }

    std::vector<std::string> LinesOf(std::string_view text)
    {
        std::vector<std::string> lines;

        while (!text.empty())
        {
            const size_t end = std::min(text.find('\n'), text.size());
            std::string_view line = text.substr(0, end);
            text.remove_prefix(std::min(end + 1, text.size()));
            line.remove_suffix(line.ends_with('\r') ? 1 : 0);
            lines.emplace_back(line);
        }

        return lines;
    }
}

MCFitText::MCFitText(std::string_view text) : _Lines(LinesOf(text)), _LineEnd("\n")
{
    if (const size_t end = text.find('\n'); end != std::string_view::npos && end > 0 && text[end - 1] == '\r')
    {
        _LineEnd = "\r\n";
    }
}

bool MCFitText::HasBlock(std::string_view block) const
{
    return std::ranges::any_of(_Lines, [block](std::string_view line) { return BlockOf(line) == block; });
}

std::optional<size_t> MCFitText::Find(std::string_view block, std::string_view name) const
{
    const auto start = std::ranges::find_if(_Lines, [block](std::string_view line) { return BlockOf(line) == block; });

    if (start == _Lines.end())
    {
        return std::nullopt;
    }

    const auto end =
        std::find_if(std::next(start), _Lines.end(), [](std::string_view line) { return BlockOf(line).has_value(); });
    const auto found =
        std::find_if(std::next(start), end, [name](std::string_view line) { return SameWord(NameOf(line), name); });
    return found != end ? std::optional(static_cast<size_t>(std::distance(_Lines.begin(), found))) : std::nullopt;
}

std::optional<std::string> MCFitText::Value(std::string_view block, std::string_view name) const
{
    const std::optional<size_t> line = Find(block, name);
    return line.has_value() ? std::optional(std::string(ValueOf(_Lines[*line]))) : std::nullopt;
}

std::optional<double> MCFitText::Number(std::string_view block, std::string_view name) const
{
    const std::string value = Value(block, name).value_or("");
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    // "inf" and "nan" are numbers to strtod.
    return end != value.c_str() && std::isfinite(number) ? std::optional(number) : std::nullopt;
}

std::vector<std::string> MCFitText::Blocks() const
{
    std::vector<std::string> blocks;

    for (const std::string& line : _Lines)
    {
        if (const std::optional<std::string_view> block = BlockOf(line);
            block.has_value() && !std::ranges::contains(blocks, *block))
        {
            blocks.emplace_back(*block);
        }
    }

    return blocks;
}

size_t MCFitText::EndOf(size_t line) const
{
    const std::string_view first = _Lines[line];
    const size_t listed = ListedIn(first);
    size_t read = ValuesIn(WrittenIn(first.substr(first.find('=') + 1)));
    size_t end = line + 1;

    // Only a list has further lines: the game reads on until it has them all.
    for (size_t next = end; read < listed && next < _Lines.size() && NameOf(_Lines[next]).empty() &&
                            !BlockOf(_Lines[next]).has_value() && !SameWord(Trimmed(_Lines[next]), FitEnd);
         next++)
    {
        if (const size_t more = ValuesIn(WrittenIn(_Lines[next])); more > 0)
        {
            read += more;
            end = next + 1;
        }
    }

    return end;
}

std::vector<MCFitEntry> MCFitText::Entries() const
{
    std::vector<MCFitEntry> entries;
    std::set<std::string, std::less<>> blocks;
    std::set<std::string, std::less<>> names;
    std::string block;
    // The game finds nothing in a second block of a name, nor before the first.
    bool isFound = false;

    for (size_t i = 0; i < _Lines.size(); i++)
    {
        const std::string_view line = _Lines[i];

        if (const std::optional<std::string_view> started = BlockOf(line); started.has_value())
        {
            block = *started;
            isFound = blocks.insert(block).second;
            names.clear();
            continue;
        }

        const std::string_view name = NameOf(line);
        std::string folded(name);
        std::ranges::transform(folded, folded.begin(), [](char letter)
                               { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); });

        if (name.empty() || !isFound || !names.insert(std::move(folded)).second)
        {
            continue;
        }

        const std::string_view text = Trimmed(line);
        MCFitEntry entry{.Block = block,
                         .Type = std::string(text.substr(0, text.find_first_of(Blanks))),
                         .Name = std::string(name),
                         .Value = std::string(WrittenIn(line.substr(line.find('=') + 1)))};

        for (const size_t end = EndOf(i); i + 1 < end; i++)
        {
            entry.Value += '\n';
            entry.Value += WrittenIn(_Lines[i + 1]);
        }

        entries.push_back(std::move(entry));
    }

    return entries;
}

void MCFitText::Set(std::string_view block, std::string_view type, std::string_view name, std::string_view value)
{
    std::vector<std::string> lines = LinesOf(value);
    const std::string first = lines.empty() ? std::string() : lines.front();

    if (const std::optional<size_t> line = Find(block, name); line.has_value())
    {
        _Lines.erase(_Lines.begin() + static_cast<ptrdiff_t>(*line + 1),
                     _Lines.begin() + static_cast<ptrdiff_t>(EndOf(*line)));
        std::string& text = _Lines[*line];
        text.erase(text.find('=') + 1);
        text += ' ';
        text += first;
    }
    else
    {
        if (!HasBlock(block))
        {
            Add(std::format("[{}]\n\n", block));
        }

        const auto start =
            std::ranges::find_if(_Lines, [block](std::string_view line) { return BlockOf(line) == block; });
        _Lines.insert(std::next(start), std::format("{} {} = {}", type, name, first));
    }

    if (lines.size() > 1)
    {
        const std::optional<size_t> at = Find(block, name);
        _Lines.insert(_Lines.begin() + static_cast<ptrdiff_t>(at.value_or(0) + 1), std::next(lines.begin()),
                      lines.end());
    }
}

void MCFitText::Remove(std::string_view block, std::string_view name)
{
    if (const std::optional<size_t> line = Find(block, name); line.has_value())
    {
        _Lines.erase(_Lines.begin() + static_cast<ptrdiff_t>(*line),
                     _Lines.begin() + static_cast<ptrdiff_t>(EndOf(*line)));
    }
}

void MCFitText::RemoveBlocks(const std::function<bool(std::string_view)>& goes)
{
    bool isGoing = false;
    std::erase_if(_Lines,
                  [&](std::string_view line)
                  {
                      if (const std::optional<std::string_view> block = BlockOf(line); block.has_value())
                      {
                          isGoing = goes(*block);
                      }
                      else if (SameWord(Trimmed(line), FitEnd))
                      {
                          isGoing = false;
                      }

                      return isGoing;
                  });
}

void MCFitText::Add(std::string_view lines)
{
    const auto end =
        std::ranges::find_if(_Lines, [](std::string_view line) { return SameWord(Trimmed(line), FitEnd); });
    const std::vector<std::string> added = LinesOf(lines);
    _Lines.insert(end, added.begin(), added.end());
}

std::string MCFitText::Text() const
{
    std::string text;

    for (const std::string& line : _Lines)
    {
        text += line;
        text += _LineEnd;
    }

    return text;
}
