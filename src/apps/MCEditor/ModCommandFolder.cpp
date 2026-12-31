#include "stdafx.h"
#include "MapCommandParts.h"
#include "MapPack.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCModChanges.h"
#include "logistics/MCModsFolder.h"
#include "platform/MCTrash.h"

#include <format>

// The mod command's folder (logistics/MCModsFolder.h): the mods of the game's Mods folder listed, one put there or taken
// out, and a mod packed as the one file its author sends.

namespace
{
    constexpr std::string_view ZIP_EXTENSION = ".zip";
    constexpr std::string_view INDENT = "  ";

    /// <summary>A line of the names in <paramref name="files"/> after what's said of them; nothing without any.</summary>
    void addLoose(CommandReport& report, std::string_view json, std::string_view said,
                  const std::vector<std::string>& files)
    {
        report.json[json] = files;
        report.text += files.empty() ? "" : std::format("{}: {}.\n", said, MCMapPackage::NamesOf(files));
    }

    /// <summary>
    /// Why the zip of the mod in <paramref name="folder"/>, whose id is <paramref name="id"/>, can't be written to
    /// <paramref name="to"/>, a sentence; nothing when it can. It takes the place of the mod's last one alone.
    /// </summary>
    std::optional<std::string> whyNotPackTo(const std::filesystem::path& to, const std::filesystem::path& folder,
                                            std::string_view id, const MCModBase& base)
    {
        std::error_code error;

        if (!isSameName(pathText(to.extension()), ZIP_EXTENSION))
        {
            return std::format("The mod's file must be a {} file, not {}.", ZIP_EXTENSION, pathText(to.filename()));
        }

        // The next one would have this one in it. Wherever a link in either leads.
        if (const std::filesystem::path within = std::filesystem::weakly_canonical(to, error).lexically_relative(
                std::filesystem::weakly_canonical(folder, error));
            !within.empty() && *within.begin() != "..")
        {
            return "The mod's file can't be in the mod's folder. Name a file in another folder.";
        }

        if (!std::filesystem::exists(to, error))
        {
            return std::nullopt;
        }

        const std::expected<MCModPackage::MCMod, std::string> there = MCModPackage::Read(to, base);
        return !id.empty() && there.has_value() && there->Facts.Id == id
                   ? std::nullopt
                   : std::optional(std::format("{} is there already, and it isn't this mod's last file. Name another "
                                               "file.",
                                               pathText(to)));
    }
}

CommandReport modListCommand(const CommandOptions&)
{
    const CommandResult<MCModBase> base = openModBase();

    if (!base)
    {
        return CommandReport::notRun(base.error());
    }

    const std::filesystem::path game = editorPlaces().Game;
    const bool isPlayerKnown = !commandPlayerFolder().empty();
    const std::vector<MCModsFolder::MCThere> mods = MCModsFolder::Look(game, commandPlayerFolder(), *base);
    CommandReport report;
    report.json["folder"] = pathText(game / MCModsFolder::Folder);
    report.json["mods"] = MCOrderedJson::array();
    report.text = mods.empty() ? std::format("No mods are added: {} has none.\n", MCModsFolder::Folder)
                               : std::format("{} added:\n", counted(mods.size(), "mod", "mods"));

    for (const MCModsFolder::MCThere& mod : mods)
    {
        const std::string& file = mod.Listed.Name;
        MCOrderedJson json = mod.Why.empty() ? modJson(mod.Mod.Facts) : MCOrderedJson::object();
        json["file"] = file;
        report.text += INDENT;
        report.text += !mod.Why.empty() || isSameName(modText(mod.Mod.Facts), file)
                           ? file
                           : std::format("{}: {}", modText(mod.Mod.Facts), file);

        // The editor alone doesn't know whose list it is.
        if (isPlayerKnown)
        {
            json["on"] = mod.Listed.On;
            report.text += mod.Listed.On ? ", on" : ", off";
        }

        report.text += "\n";

        if (!mod.Why.empty())
        {
            json["why"] = mod.Why;
            report.text += std::format("{}{}The game can't use it. {}\n", INDENT, INDENT, mod.Why);
        }

        addLeftOut(report, json, mod.Mod.LeftOut, "    ");
        report.json["mods"].push_back(std::move(json));
    }

    addLoose(report, "loose",
             std::format("Put each mod in its own folder. These files in {} are in none", MCModsFolder::Folder),
             MCModsFolder::In(game).Loose);
    addLoose(report, "in the game's folder",
             std::format("Move these files from the game's folder to a folder in {}", MCModsFolder::Folder),
             MCModsFolder::LooseInGame(game));
    return report;
}

CommandReport modAddCommand(const CommandOptions& options)
{
    const CommandResult<MCModBase> base = openModBase();

    if (!base)
    {
        return CommandReport::notRun(base.error());
    }

    const std::filesystem::path from = pathFrom(options, options.name);
    const std::expected<MCModsFolder::MCAdded, std::string> added =
        MCModsFolder::Add(editorPlaces().Game, commandPlayerFolder(), from, *base);

    if (!added)
    {
        return CommandReport::notRun(std::format("{} wasn't added. {}", options.name, added.error()));
    }

    CommandReport report;
    report.json = modJson(added->Mod.Facts);
    report.json["file"] = pathText(added->At);
    report.json["was there"] = added->WasThere;
    report.text = std::format("{}{}", added->WasThere ? "It was there already: " : "Added ", modText(added->Mod.Facts));

    if (added->Replaced.has_value())
    {
        report.json["replaced"] = *added->Replaced;
        const std::string which = added->Replaced->empty() ? "the one before" : "version " + *added->Replaced;
        report.text += std::format(", in place of {}, which is in the {}", which, MCTrash::Name);
    }

    report.text += std::format("\n{}{}\n", INDENT, pathText(added->At));
    addLeftOut(report, report.json, added->Mod.LeftOut, INDENT);

    if (!added->WasThere)
    {
        report.text += std::format("{}It's off. Turn it on in MODS, in the game's main menu.\n", INDENT);
    }

    return report;
}

CommandReport modRemoveCommand(const CommandOptions& options)
{
    const CommandResult<MCModBase> base = openModBase();

    if (!base)
    {
        return CommandReport::notRun(base.error());
    }

    const std::expected<MCModsFolder::MCThere, std::string> removed =
        MCModsFolder::Remove(editorPlaces().Game, commandPlayerFolder(), options.name, *base);

    if (!removed)
    {
        return CommandReport::notRun(removed.error());
    }

    CommandReport report;
    const bool isRead = removed->Why.empty();
    report.json = isRead ? modJson(removed->Mod.Facts) : MCOrderedJson::object();
    report.json["file"] = pathText(removed->At);
    report.text = std::format("Removed {}\n{}It's in the {}.\n",
                              isRead ? modText(removed->Mod.Facts) : removed->Listed.Name, INDENT, MCTrash::Name);
    return report;
}

CommandReport modPackCommand(const CommandOptions& options)
{
    const CommandResult<MCModBase> base = openModBase();

    if (!base)
    {
        return CommandReport::notRun(base.error());
    }

    const std::filesystem::path given = pathFrom(options, options.name);
    // Without the slash a folder's name may end in.
    const std::filesystem::path folder = given.has_filename() ? given : given.parent_path();
    std::error_code error;

    if (!std::filesystem::is_directory(folder, error))
    {
        return CommandReport::notRun(
            std::format("{} isn't a folder. Put the mod's files in a folder of their own.", options.name));
    }

    const std::string version = options.version.empty() ? "1" : options.version;

    if (!MCMapPackage::IsVersion(version))
    {
        return CommandReport::notRun(std::format("A version is a number, as 1 or 1.2, not \"{}\".", version));
    }

    const std::vector<std::string> authors = authorsIn(options.author);

    if (authors.size() > MCModPackage::MostAuthors || !std::ranges::all_of(authors, MCMapPackage::IsName) ||
        (authors.empty() && !options.author.empty()))
    {
        return CommandReport::notRun(
            std::format("--author takes a name, or up to {} with commas between them.", MCModPackage::MostAuthors));
    }

    const std::expected<MCModPackage::MCPacked, std::string> packed =
        MCModPackage::Pack(folder, version, authors, *base);

    if (!packed)
    {
        return CommandReport::notRun(std::format("{} can't be packed. {}", options.name, packed.error()));
    }

    if (packed->Facts.empty() && !(options.author.empty() && options.version.empty()))
    {
        return CommandReport::notRun(std::format("{} has a {} already. Write its author and version there.",
                                                 options.name, MCModPackage::FactsName));
    }

    const std::filesystem::path to = pathFrom(
        options, options.more.empty() ? pathText(folder.filename()) + std::string(ZIP_EXTENSION) : options.more[0]);

    if (const std::optional<std::string> why = whyNotPackTo(to, folder, packed->Mod.Facts.Id, *base); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    // Its facts first: a zip without them in the folder would be another mod's at the next.
    const std::filesystem::path facts = folder / MCModPackage::FactsName;

    for (const auto& [path, bytes] :
         {std::pair(facts, std::span(reinterpret_cast<const uint8_t*>(packed->Facts.data()), packed->Facts.size())),
          std::pair(to, std::span<const uint8_t>(packed->Zip))})
    {
        if (!bytes.empty() && !MCMapPackage::ReplaceBytes(path, bytes))
        {
            return CommandReport::notRun(std::format("{} can't be written.", pathText(path)));
        }
    }

    CommandReport report;
    report.json = modJson(packed->Mod.Facts);
    report.json["file"] = pathText(to);
    report.json["files"] = packed->Files;
    report.json["bytes"] = packed->Zip.size();
    report.text = std::format("{}\n  {}, {}, {}\n", pathText(to), modText(packed->Mod.Facts),
                              counted(packed->Files, "file", "files"), sizeText(packed->Zip.size()));

    if (!packed->Facts.empty())
    {
        report.json["written"] = pathText(facts);
        report.text += std::format("  {}\n  It's new: it says the mod's name, version and authors. Change it as you "
                                   "like, but not its id.\n",
                                   pathText(facts));
    }

    // All that check tells of.
    const MCModRead read = MCModChanges::Read(packed->Mod, *base);
    addLeftOut(report, report.json, read.LeftOut, INDENT);
    addLacking(report, report.json, read.Lacking, INDENT);
    report.end = read.LeftOut.empty() ? CommandEnd::Done : CommandEnd::Mistakes;
    report.text +=
        std::format("  Whoever gets it puts it in the {} folder of the game's folder.\n", MCModsFolder::Folder);
    return report;
}
