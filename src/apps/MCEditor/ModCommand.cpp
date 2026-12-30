#include "stdafx.h"
#include "MapCommandParts.h"
#include "EditorFiles.h"
#include "lib/MCFitText.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCModChanges.h"

#include <format>
#include <map>

// The mod command (MapCommand.h's MOD_COMMAND_OPTION): mods read against the game and joined, with nothing written.

namespace
{
    constexpr std::string_view USAGE =
        "--mod check <folder or zip> [more mods] [--data <game folder>] [--json]\n"
        "\n"
        "Tells what each mod changes in the game, and what the game can't use in it. With more\n"
        "than one, it also tells where two mods change the same thing: the first one is used.\n"
        "Put each mod in its own folder or zip. Nothing is changed or added.\n"
        "\n"
        "The exit code is 0 when the game can use all of it, 1 when something is left out, and\n"
        "2 when it couldn't run.\n";

    constexpr std::string_view CHECK = "check";
    constexpr std::string_view JSON_OPTION = "--json";
    constexpr std::string_view OPTION_START = "--";
    constexpr std::string_view INDENT = "  ";
    /// <summary>How long a value may be to be shown as it was and is.</summary>
    constexpr size_t LONGEST_SHOWN = 40;

    /// <summary>What a change is called in the JSON.</summary>
    std::string_view wordOf(MCModKind kind)
    {
        switch (kind)
        {
            case MCModKind::PartValue:
                return "part value";
            case MCModKind::Part:
                return "part";
            case MCModKind::Entry:
                return "value";
            case MCModKind::Equipment:
                return "equipment";
            case MCModKind::Sold:
                return "sold";
            case MCModKind::Stock:
                return "stock";
            case MCModKind::Order:
                return "order";
            case MCModKind::Picture:
                return "picture";
            case MCModKind::Points:
                return "points";
            case MCModKind::Company:
                return "company";
            case MCModKind::File:
                return "file";
        }

        return "";
    }

    /// <summary>The names of parts and units, as the game and the mods read have them.</summary>
    class ThingNames
    {
    public:
        ThingNames(const MCModBase& base, const std::vector<MCModRead>& mods) : _base(base)
        {
            const std::vector<uint8_t> table = base.Read(MCModParts::Path).value_or(std::vector<uint8_t>());
            const MCModParts parts(std::string_view(reinterpret_cast<const char*>(table.data()), table.size()));

            for (size_t part = 0; part < parts.Count(); part++)
            {
                _names[std::to_string(part)] = parts.NameOf(part);
            }

            for (const MCModRead& mod : mods)
            {
                for (const MCModChange& change : mod.Changes)
                {
                    if (change.Kind == MCModKind::Part && _names[change.Item].empty())
                    {
                        _names[change.Item] = MCModParts::FieldsOf(*change.Now)[1];
                    }
                }
            }
        }

        /// <summary>"Machine Gun (105)": two parts may have one name.</summary>
        std::string of(const std::string& part) const
        {
            const auto found = _names.find(part);
            return found == _names.end() || found->second.empty() ? std::format("Part {}", part)
                                                                  : std::format("{} ({})", found->second, part);
        }

        /// <summary>"Elem. Carrier (pv20400)" for one of the game's units; any other file by its path.</summary>
        std::string ofFile(const std::string& path) const
        {
            constexpr std::string_view UNITS = "data/missions/profiles/";
            const std::optional<std::vector<uint8_t>> bytes = path.starts_with(UNITS) ? _base.Read(path) : std::nullopt;
            const std::optional<std::string> name =
                bytes.has_value() ? MCFitText(std::string(bytes->begin(), bytes->end())).Value("General", "Name")
                                  : std::nullopt;
            const std::string file = path.substr(path.rfind('/') + 1);
            return name.has_value() ? std::format("{} ({})", utf8(name->c_str()), file.substr(0, file.rfind('.')))
                                    : path;
        }

    private:
        const MCModBase& _base;
        std::map<std::string, std::string> _names;
    };

    /// <summary>What a change, or a clash, is of: a part by its name, anything else by its file.</summary>
    std::string subjectOf(MCModKind kind, const std::string& path, const std::string& item, const ThingNames& names)
    {
        return kind == MCModKind::Part || kind == MCModKind::PartValue ? names.of(item) : names.ofFile(path);
    }

    /// <summary>A value on one line, short enough to read; nothing for one that isn't.</summary>
    std::optional<std::string> shownValue(const std::optional<std::string>& value)
    {
        return value.has_value() && value->size() <= LONGEST_SHOWN && !value->contains('\n') ? value : std::nullopt;
    }

    /// <summary>A change as a line under its subject says it; empty for one that's only counted.</summary>
    std::string lineOf(const MCModChange& change)
    {
        const std::optional<std::string> was = shownValue(change.Was);
        const std::optional<std::string> now = shownValue(change.Now);

        switch (change.Kind)
        {
            case MCModKind::PartValue:
            case MCModKind::Entry:
            {
                // A unit's engine and its armor both have a Tonnage.
                const std::string name =
                    change.Kind == MCModKind::Entry ? std::format("{} {}", change.Item, change.Name) : change.Name;
                return was.has_value() && now.has_value() ? std::format("{}: {}, was {}", name, *now, *was)
                       : now.has_value()                  ? std::format("{}: {}", name, *now)
                                                          : std::format("{}: changed", name);
            }
            case MCModKind::Part:
                return change.Was.has_value() ? "another kind of part" : "a new part";
            case MCModKind::Equipment:
                return "what it carries";
            case MCModKind::Points:
                return std::format("points at the start: {}, was {}", now.value_or("?"), was.value_or("none"));
            case MCModKind::Company:
                return "the 'Mechs, vehicles and pilots at the start";
            case MCModKind::File:
                return change.Was.has_value() ? "the whole file" : "a new file";
            default:
                return {};
        }
    }

    /// <summary>The changes of a kind that's only counted, as a line under its file.</summary>
    std::string countLine(MCModKind kind, size_t count)
    {
        switch (kind)
        {
            case MCModKind::Sold:
                return std::format("the shop: {}", counted(count, "thing", "things"));
            case MCModKind::Stock:
                return std::format("the spare parts: {}", counted(count, "part", "parts"));
            case MCModKind::Order:
                return std::format("the order in the shop: {}", counted(count, "part", "parts"));
            case MCModKind::Picture:
                return std::format("the pictures: {}", counted(count, "part", "parts"));
            default:
                return {};
        }
    }

    void addChanges(CommandReport& report, MCOrderedJson& json, const MCModRead& mod, const ThingNames& names)
    {
        // By subject, in the order they come.
        std::vector<std::pair<std::string, std::vector<std::string>>> subjects;
        std::map<std::pair<std::string, MCModKind>, size_t> counts;
        const auto linesOf = [&subjects](const std::string& subject) -> std::vector<std::string>&
        {
            const auto found =
                std::ranges::find(subjects, subject, &std::pair<std::string, std::vector<std::string>>::first);
            return found != subjects.end() ? found->second
                                           : subjects.emplace_back(subject, std::vector<std::string>()).second;
        };

        for (const MCModChange& change : mod.Changes)
        {
            const std::string subject = subjectOf(change.Kind, change.Path, change.Item, names);
            std::vector<std::string>& lines = linesOf(subject);

            if (const std::string line = lineOf(change); !line.empty())
            {
                lines.push_back(line);
            }
            else
            {
                counts[{subject, change.Kind}]++;
            }

            MCOrderedJson one = {{"kind", wordOf(change.Kind)}, {"file", change.Path}};

            for (const auto& [name, text] :
                 {std::pair("item", &change.Item), std::pair("name", &change.Name), std::pair("type", &change.Type)})
            {
                if (!text->empty())
                {
                    one[name] = *text;
                }
            }

            one["was"] = change.Was.has_value() ? MCOrderedJson(*change.Was) : MCOrderedJson();
            one["now"] = change.Now.has_value() ? MCOrderedJson(*change.Now) : MCOrderedJson();
            json["changes"].push_back(std::move(one));
        }

        for (const auto& [what, count] : counts)
        {
            linesOf(what.first).push_back(countLine(what.second, count));
        }

        report.text += subjects.empty() ? "It changes nothing in the game.\n" : "It changes:\n";

        for (const auto& [subject, lines] : subjects)
        {
            report.text += std::format("{}{}\n", INDENT, subject);

            for (const std::string& line : lines)
            {
                report.text += std::format("{}{}{}\n", INDENT, INDENT, line);
            }
        }
    }

    void addMod(CommandReport& report, const MCModRead& mod, const ThingNames& names)
    {
        const MCModPackage::MCFacts& facts = mod.Facts;
        MCOrderedJson json = {{"name", facts.Name},
                              {"id", facts.Id},
                              {"version", facts.Version},
                              {"authors", facts.Authors},
                              {"summary", facts.Summary},
                              {"changes", MCOrderedJson::array()},
                              {"leftOut", MCOrderedJson::array()}};
        report.text += std::format("{}{}{}\n", facts.Name, facts.Version.empty() ? "" : " " + facts.Version,
                                   facts.Authors.empty() ? "" : ", by " + MCMapPackage::NamesOf(facts.Authors));
        addChanges(report, json, mod, names);

        if (!mod.LeftOut.empty())
        {
            report.text += "The game leaves out:\n";
            report.end = CommandEnd::Mistakes;
        }

        for (const MCModPackage::MCLeftOut& left : mod.LeftOut)
        {
            report.text += std::format("{}{}: {}\n", INDENT, left.File, left.Why);
            json["leftOut"].push_back({{"file", left.File}, {"why", left.Why}});
        }

        report.text += '\n';
        report.json["mods"].push_back(std::move(json));
    }

    void addClashes(CommandReport& report, const std::vector<MCModRead>& mods, const std::vector<MCModClash>& clashes,
                    const ThingNames& names)
    {
        report.json["clashes"] = MCOrderedJson::array();
        report.text += clashes.empty() ? "The mods don't change the same things differently.\n"
                                       : "Two mods change the same thing here. The first one in the list is used:\n";

        for (const MCModClash& clash : clashes)
        {
            const bool isPart = clash.Kind == MCModKind::Part || clash.Kind == MCModKind::PartValue;
            const std::string item = isPart || clash.Item.empty() ? "" : std::format(" [{}]", clash.Item);
            const std::string subject = subjectOf(clash.Kind, clash.Path, clash.Item, names) + item;
            const std::string what = clash.Names.empty() ? "" : ": " + MCMapPackage::NamesOf(clash.Names);
            report.text += std::format("{}{}{}. {} is used, not {}.\n", INDENT, subject, what,
                                       mods[clash.Used].Facts.Name, mods[clash.Unused].Facts.Name);
            report.json["clashes"].push_back({{"kind", wordOf(clash.Kind)},
                                              {"file", clash.Path},
                                              {"item", clash.Item},
                                              {"names", clash.Names},
                                              {"used", clash.Used},
                                              {"unused", clash.Unused}});
        }
    }
}

CommandReport modCommand(std::span<const std::string> arguments)
{
    std::vector<std::string> words;

    for (const std::string& argument : arguments)
    {
        if (argument.starts_with(OPTION_START) && argument != MOD_COMMAND_OPTION && argument != JSON_OPTION)
        {
            return CommandReport::notRun(
                std::format("{} isn't an option of {}.\n\n{}", argument, MOD_COMMAND_OPTION, USAGE));
        }

        if (!argument.starts_with(OPTION_START))
        {
            words.push_back(argument);
        }
    }

    if (words.size() < 2 || words.front() != CHECK)
    {
        return CommandReport::notRun(std::string(USAGE));
    }

    const std::expected<MCModBase, std::string> base =
        MCModBase::Open(std::filesystem::path(static_cast<LPCTSTR>(EditorDataPath())));

    if (!base.has_value())
    {
        return CommandReport::notRun(base.error());
    }

    std::vector<MCModRead> mods;

    for (const std::string& word : words | std::views::drop(1))
    {
        const std::filesystem::path path(std::u8string(word.begin(), word.end()));
        std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(path, *base);

        if (!mod.has_value())
        {
            return CommandReport::notRun(std::format("{} can't be used. {}", word, mod.error()));
        }

        mods.push_back(MCModChanges::Read(std::move(*mod), *base));
    }

    CommandReport report;
    const ThingNames names(*base, mods);

    for (const MCModRead& mod : mods)
    {
        addMod(report, mod, names);
    }

    if (mods.size() > 1)
    {
        addClashes(report, mods, MCModChanges::Join(mods, *base).Clashes, names);
    }

    return report;
}
