// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "mission/MCBuildingLabels.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <optional>
#include <set>
#include <system_error>

namespace
{
    constexpr std::string_view Blanks = " \t\r";
    /// <summary>The line that ends a FIT file.</summary>
    constexpr std::string_view FitEnd = "FITend";
    /// <summary>What ends a match's copy of the mission's file wherever it is on a line (MCLogistics::PrepareMultiplayerScenario).</summary>
    constexpr std::array<std::string_view, 2> CopyEnds = {"[Campaign]", FitEnd};

    std::string PartEntry(size_t label)
    {
        return std::format("l Part{}", label);
    }

    std::string TextEntry(size_t label)
    {
        return std::format("st Label{}", label);
    }

    std::string_view Trimmed(std::string_view text)
    {
        const size_t first = text.find_first_not_of(Blanks);
        return first == std::string_view::npos ? std::string_view()
                                               : text.substr(first, text.find_last_not_of(Blanks) - first + 1);
    }

    /// <summary>Takes the next line that isn't blank off <paramref name="text"/>; none at its end.</summary>
    std::optional<std::string_view> TakeLine(std::string_view& text)
    {
        while (!text.empty())
        {
            const size_t end = std::min(text.find('\n'), text.size());
            const std::string_view line = Trimmed(text.substr(0, end));
            text.remove_prefix(std::min(end + 1, text.size()));

            if (!line.empty())
            {
                return line;
            }
        }

        return std::nullopt;
    }

    /// <summary>What <paramref name="line"/> sets <paramref name="entry"/> to; none when it doesn't.</summary>
    std::optional<std::string_view> ValueOf(std::optional<std::string_view> line, std::string_view entry)
    {
        if (!line.has_value() || !line->starts_with(entry))
        {
            return std::nullopt;
        }

        const std::string_view rest = Trimmed(line->substr(entry.size()));
        return rest.starts_with('=') ? std::optional(Trimmed(rest.substr(1))) : std::nullopt;
    }

    std::optional<int32_t> WholeNumber(std::string_view text)
    {
        int32_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        return error == std::errc() && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
    }

    /// <summary>The name between the quotation marks that <paramref name="value"/> is.</summary>
    std::optional<std::string_view> NameIn(std::string_view value)
    {
        constexpr char Quote = '"';

        if (value.size() < 2 || !value.starts_with(Quote) || !value.ends_with(Quote))
        {
            return std::nullopt;
        }

        const std::string_view name = value.substr(1, value.size() - 2);
        return name.size() <= MCBuildingLabels::LongestText && MCBuildingLabels::CanBe(name) ? std::optional(name)
                                                                                             : std::nullopt;
    }
}

bool MCBuildingLabels::CanBe(std::string_view text)
{
    return std::ranges::none_of(text, [](char letter) { return letter == '"' || (letter >= '\0' && letter < ' '); }) &&
           std::ranges::none_of(CopyEnds, [text](std::string_view end) { return text.contains(end); });
}

std::vector<std::string> MCBuildingLabels::Lines(const std::vector<MCBuildingLabel>& labels)
{
    std::vector<std::string> lines;

    if (labels.empty())
    {
        return lines;
    }

    lines.push_back(std::format("[{}]", Block));

    for (size_t i = 0; i < labels.size(); i++)
    {
        lines.push_back(std::format("{} = {}", PartEntry(i), labels[i].PartId));
        lines.push_back(std::format("{} = \"{}\"", TextEntry(i), labels[i].Text));
    }

    return lines;
}

MCBuildingLabelsRead MCBuildingLabels::In(std::string_view fit)
{
    MCBuildingLabelsRead read;
    const std::string heading = std::format("[{}]", Block);
    std::optional<std::string_view> line = TakeLine(fit);

    while (line.has_value() && *line != heading)
    {
        line = TakeLine(fit);
    }

    std::set<int32_t> named;

    for (line = TakeLine(fit); line.has_value() && !line->starts_with('[') && *line != FitEnd; line = TakeLine(fit))
    {
        const size_t label = read.Labels.size();
        const std::optional<int32_t> part = ValueOf(line, PartEntry(label)).and_then(WholeNumber);
        const std::optional<std::string_view> name = ValueOf(TakeLine(fit), TextEntry(label)).and_then(NameIn);

        if (!part.has_value() || !name.has_value() || label >= Most || !named.insert(*part).second)
        {
            read.IsWhole = false;
            break;
        }

        read.Labels.push_back({.PartId = *part, .Text = std::string(*name)});
    }

    return read;
}
