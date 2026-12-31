#include "stdafx.h"
#include "MapCommandParts.h"
#include "MapPack.h"
#include "lib/MCFitText.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCModChanges.h"

#include <format>
#include <map>

// The mod command (MapCommand.h's MOD_COMMAND_OPTION): its verbs, and check: mods read against the game and joined, with
// nothing written. The verbs that write are ModCommandFolder.cpp's.

namespace
{
    constexpr std::string_view USAGE =
        "--mod <what> <folder, zip or name> [options] [--data <game folder>] [--json]\n"
        "\n"
        "  check <folder or zip> [more mods]\n"
        "                   what each mod changes in the game, and what the game can't use in\n"
        "                   it; with more than one, also where two mods change the same thing:\n"
        "                   the first one is used\n"
        "  pack <folder> [file.zip]\n"
        "                   the mod as one file to send, or FOLDER.zip in this folder; the first\n"
        "                   time it also writes the mod's mod.json, with --author \"a name\" and\n"
        "                   --version 1.2, or 1 without it\n"
        "  add <folder or zip>\n"
        "                   puts a copy in the game's Mods folder, off; turn it on in MODS\n"
        "  remove <mod>     puts an added mod in the system's Trash or Recycle Bin\n"
        "  list             the added mods, which are on, and why the game can't use one\n"
        "\n"
        "Put each mod in its own folder or zip. A name with a space goes in quotes.\n"
        "The exit code is 0 when it's done, 1 when check or pack finds something in the mod that\n"
        "the game leaves out, and 2 when it couldn't run.\n";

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
        MCOrderedJson json = modJson(mod.Facts);
        // As a report of the game's says it.
        json["fingerprint"] = MCModChanges::Fingerprint(mod);
        json["changes"] = MCOrderedJson::array();
        report.text += modText(mod.Facts) + "\n";
        addChanges(report, json, mod, names);
        addLeftOut(report, json, mod.LeftOut, "");
        addLacking(report, json, mod.Lacking, "");
        report.end = mod.LeftOut.empty() ? report.end : CommandEnd::Mistakes;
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

const CommandSet& modCommands()
{
    constexpr std::string_view FOLDER_OR_ZIP = "a mod: its folder or zip";
    static const CommandSet ALL = {
        .option = MOD_COMMAND_OPTION,
        .thing = "mod",
        .usage = USAGE,
        .verbs = {{.name = "check", .run = modCheckCommand, .options = {}, .takes = FOLDER_OR_ZIP, .mayTake = SIZE_MAX},
                  {.name = "pack",
                   .run = modPackCommand,
                   .options = {"--author", "--version"},
                   .takes = "a mod's folder",
                   .mayTake = 1},
                  {.name = "add", .run = modAddCommand, .options = {}, .takes = FOLDER_OR_ZIP},
                  {.name = "remove", .run = modRemoveCommand, .options = {}, .takes = "a mod's name"},
                  {.name = "list", .run = modListCommand, .options = {}, .takes = ""}}};
    return ALL;
}

CommandResult<MCModBase> openModBase()
{
    const std::optional<std::string> why = whyNotGameFolder();
    return why.has_value() ? CommandResult<MCModBase>(std::unexpected(*why)) : MCModBase::Open(editorPlaces().Game);
}

std::string modText(const MCModPackage::MCFacts& facts)
{
    return std::format("{}{}{}", facts.Name, facts.Version.empty() ? "" : " " + facts.Version,
                       facts.Authors.empty() ? "" : ", by " + MCMapPackage::NamesOf(facts.Authors));
}

MCOrderedJson modJson(const MCModPackage::MCFacts& facts)
{
    return {{"name", facts.Name},
            {"id", facts.Id},
            {"version", facts.Version},
            {"authors", facts.Authors},
            {"summary", facts.Summary}};
}

void addLeftOut(CommandReport& report, MCOrderedJson& json, const std::vector<MCModPackage::MCLeftOut>& leftOut,
                std::string_view indent)
{
    json["leftOut"] = MCOrderedJson::array();
    report.text += leftOut.empty() ? "" : std::format("{}The game leaves out:\n", indent);

    for (const MCModPackage::MCLeftOut& left : leftOut)
    {
        report.text += std::format("{}{}{}: {}\n", indent, INDENT, left.File, left.Why);
        json["leftOut"].push_back({{"file", left.File}, {"why", left.Why}});
    }
}

void addLacking(CommandReport& report, MCOrderedJson& json, const std::vector<MCModPackage::MCLeftOut>& lacking,
                std::string_view indent)
{
    json["lacking"] = MCOrderedJson::array();
    report.text +=
        lacking.empty() ? "" : std::format("{}The game's own values are used where a file hasn't them:\n", indent);

    for (const MCModPackage::MCLeftOut& file : lacking)
    {
        report.text += std::format("{}{}{}: {}\n", indent, INDENT, file.File, file.Why);
        json["lacking"].push_back({{"file", file.File}, {"what", file.Why}});
    }
}

CommandReport modCheckCommand(const CommandOptions& options)
{
    const CommandResult<MCModBase> base = openModBase();

    if (!base)
    {
        return CommandReport::notRun(base.error());
    }

    std::vector<std::string> words = {options.name};
    words.insert(words.end(), options.more.begin(), options.more.end());
    std::vector<MCModRead> mods;

    for (const std::string& word : words)
    {
        std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(pathFrom(options, word), *base);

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
